/* SPDX-License-Identifier: GPL-3.0-only */
// AES register sequence adapted from GodMode9 crypto/aes.c (original by
// megazig, alignment changes by d0k3), GPL-3.0. Only volatile CTR decryption;
// no key export, NAND writes or persistent programming.
#include "types.h"
#include "drivers/cache.h"
#include "arm9/drivers/cfg9.h"
#include "drivers/mmc/sdmmc.h"
#include "fatfs/source/ff.h"
#include "platform.h"
#include "nwm.h"
#include "system_save.h"
#include "nwm_native.h"
#include <stdio.h>
#include <string.h>

#define AES_REG(offset) (*(volatile uint32_t *)(0x10009000u + (offset)))
#define AES_BYTE(offset) (*(volatile uint8_t *)(0x10009000u + (offset)))
#define AES_ORDER_ENDIAN (0x03c00000u)
#define AES_CTR_MODE (2u << 27)
#define AES_START (1u << 31)
#define AES_FLUSH (0xc00u)

static FATFS nand_fs;
static FIL nwm_file;
static bool mounted, file_open, ready;
static NwmPartition partition;
static uint8_t nand_counter[16];
static uint32_t operation_start, read_count;
static NwmError disk_error;
static alignas(32) uint8_t sector_buffer[512];
static alignas(32) uint8_t tmd_buffer[NWM_TMD_MAX];
static alignas(32) uint8_t ncch_header[512];
static NwmContent content;
static uint8_t key_database[NWM_KEYDB_MAX];
static_assert(sizeof(NwmContent) == 64, "NWM IPC metadata size");
static FILINFO directory_entry;

static bool expired(uint32_t start, unsigned milliseconds) {
  return (uint32_t)(platform_ticks() - start) >=
         milliseconds * platform_ticks_per_ms();
}

// Keys are used only by ARM9 and erased from ordinary RAM after installation.
static void wipe_keys(void) {
  volatile uint8_t *cursor = key_database;
  for (size_t i = 0; i < sizeof(key_database); ++i) {
    cursor[i] = 0;
  }
}

static void install_key(unsigned slot, unsigned fifo, const uint8_t *key) {
  AES_REG(0) = AES_ORDER_ENDIAN | AES_FLUSH;
  AES_BYTE(0x11) = (AES_BYTE(0x11) & 0xc0u) | slot | 0x80u;
  for (unsigned i = 0; i < 4; ++i) {
    uint32_t word;
    memcpy(&word, key + 4 * i, 4);
    AES_REG(fifo) = word;
  }
}

static NwmError load_keys(const char *path, uint32_t *loaded) {
  *loaded = 0;
  // Convert only the validated SD prefix. This cannot name the private NAND
  // volume; the only NAND filename selection lives in open_nwm().
  char native_path[NWM_KEYS_PATH_MAX];
  snprintf(native_path, sizeof(native_path), "0:%s", path + 3);
  FIL key_file;
  FRESULT result = f_open(&key_file, native_path, FA_READ);
  if (result == FR_NO_FILE || result == FR_NO_PATH) {
    return NWM_OK;  // Boot-initialized keys may already be sufficient.
  }
  if (result) {
    return NWM_FILESYSTEM;
  }
  size_t size = f_size(&key_file);
  NwmError error = NWM_OK;
  UINT received = 0;
  if (!size || size > sizeof(key_database) || size % 32) {
    error = NWM_KEYDB;
  } else if (f_read(&key_file, key_database, (UINT)size, &received) ||
             received != size) {
    error = NWM_IO;
  }
  if (f_close(&key_file) && !error) {
    error = NWM_FILESYSTEM;
  }
  const uint8_t *keys[7];
  if (!error) {
    // Only retail UNITINFO is documented by this platform. Do not guess the
    // key family of an unverified development unit.
    error = getCfg9Regs()->unitinfo == UNITINFO_RETAIL
                ? nwm_keydb(key_database, size, 2, keys)
                : NWM_CRYPTO;
  }
  if (!error) {
    for (unsigned slot = 4; slot <= 5; ++slot) {
      unsigned base = (slot - 4) * 3;
      if (keys[base + 2]) {
        // A complete normal key takes precedence over its component keys.
        install_key(slot, 0x100, keys[base + 2]);
        ++*loaded;
      } else {
        if (keys[base]) {
          install_key(slot, 0x104, keys[base]);
          ++*loaded;
        }
        if (keys[base + 1]) {
          install_key(slot, 0x108, keys[base + 1]);
          ++*loaded;
        }
      }
    }
    if (keys[6]) {
      install_key(0x2c, 0x104, keys[6]);
      ++*loaded;
    }
  }
  wipe_keys();
  return error;
}

static NwmError decrypt(void *buffer,
                        size_t bytes,
                        unsigned slot,
                        const uint8_t counter[16],
                        const uint8_t *key_y) {
  if (!buffer || !bytes || bytes > NWM_IO_MAX || bytes % 16 ||
      (uintptr_t)buffer % 4) {
    return NWM_ARGUMENT;
  }
  // A previous timed-out operation is stopped and its FIFOs discarded.
  AES_REG(0) = AES_ORDER_ENDIAN | AES_FLUSH;
  if (key_y) {
    AES_BYTE(0x11) = (AES_BYTE(0x11) & 0xc0u) | slot | 0x80u;
    for (unsigned i = 0; i < 4; ++i) {
      uint32_t word;
      memcpy(&word, key_y + 4 * i, 4);
      AES_REG(0x108) = word;
    }
  }
  AES_BYTE(0x10) = (uint8_t)slot;
  AES_REG(0) |= 0x04000000u;
  for (unsigned i = 0; i < 4; ++i) {
    uint32_t word;
    memcpy(&word, counter + 4 * (3 - i), 4);
    AES_REG(0x20 + 4 * i) = word;
  }
  AES_REG(0) = 0;
  AES_REG(4) = (uint32_t)(bytes / 16) << 16;
  AES_REG(0) = AES_START | AES_CTR_MODE | AES_ORDER_ENDIAN | AES_FLUSH;
  uint32_t *words = buffer;
  uint32_t started = platform_ticks();
  for (size_t block = 0; block < bytes / 16; ++block) {
    while ((AES_REG(0) & 31) > 12) {
      if (expired(started, 250)) {
        goto timeout;
      }
    }
    for (unsigned i = 0; i < 4; ++i) {
      AES_REG(8) = words[block * 4 + i];
    }
    while (((AES_REG(0) >> 5) & 31) < 4) {
      if (expired(started, 250)) {
        goto timeout;
      }
    }
    for (unsigned i = 0; i < 4; ++i) {
      words[block * 4 + i] = AES_REG(12);
    }
  }
  while (AES_REG(0) & AES_START) {
    if (expired(started, 250)) {
      goto timeout;
    }
  }
  AES_REG(0) = AES_FLUSH;
  return NWM_OK;
timeout:
  AES_REG(0) = AES_FLUSH;
  return NWM_AES_TIMEOUT;
}

bool nwm_disk_ready(void) {
  return ready;
}
uint32_t nwm_disk_sectors(void) {
  return ready ? partition.sectors : 0;
}

static bool raw_read(void *buffer,
                     uint32_t sector,
                     unsigned count,
                     bool crypt) {
  if (!count || count > NWM_IO_MAX / 512 || ++read_count > 4096 ||
      expired(operation_start, 4000)) {
    disk_error = NWM_DEADLINE;
    return false;
  }
  if (SDMMC_readSectors(SDMMC_DEV_eMMC, sector, buffer, (uint16_t)count)) {
    disk_error = NWM_IO;
    return false;
  }
  if (crypt) {
    uint8_t counter[16];
    memcpy(counter, nand_counter, 16);
    // The 3DS NAND capacity keeps this block offset below UINT32_MAX.
    if (sector > UINT32_MAX / 32) {
      disk_error = NWM_ARGUMENT;
      return false;
    }
    nwm_add_counter(counter, sector * 32);
    disk_error = decrypt(buffer, count * 512, partition.keyslot, counter, NULL);
    if (disk_error) {
      return false;
    }
  }
  return true;
}
bool nwm_disk_read(void *buffer, uint32_t sector, uint32_t count) {
  if (!ready || !count || sector >= partition.sectors ||
      count > partition.sectors - sector) {
    return false;
  }
  uint8_t *bytes = buffer;
  // FatFs may give an unaligned buffer. Bounce through a known aligned sector.
  while (count) {
    unsigned batch = (uintptr_t)bytes % 4       ? 1
                     : count > NWM_IO_MAX / 512 ? NWM_IO_MAX / 512
                                                : count;
    void *destination = (uintptr_t)bytes % 4 ? sector_buffer : bytes;
    if (!raw_read(destination, partition.sector + sector, batch, true)) {
      return false;
    }
    if (destination != bytes) {
      memcpy(bytes, destination, 512);
    }
    bytes += batch * 512;
    sector += batch;
    count -= batch;
  }
  return true;
}

static NwmError close_nwm(void) {
  FRESULT result = FR_OK;
  if (file_open) {
    result = f_close(&nwm_file);
    file_open = false;
  }
  if (mounted) {
    FRESULT unmount = f_mount(NULL, "1:", 0);
    if (!result) {
      result = unmount;
    }
    mounted = false;
  }
  ready = false;
  memset(nand_counter, 0, sizeof(nand_counter));
  memset(tmd_buffer, 0, sizeof(tmd_buffer));
  memset(ncch_header, 0, sizeof(ncch_header));
  memset(sector_buffer, 0, sizeof(sector_buffer));
  memset(&content, 0, sizeof(content));
  return result ? NWM_FILESYSTEM : NWM_OK;
}

static bool metadata_name(const char *name) {
  if (strlen(name) != 12 ||
      (name[8] != '.' || (name[9] | 32) != 't' || (name[10] | 32) != 'm' ||
       (name[11] | 32) != 'd')) {
    return false;
  }
  for (unsigned i = 0; i < 8; ++i) {
    if (!((name[i] >= '0' && name[i] <= '9') ||
          (name[i] >= 'a' && name[i] <= 'f') ||
          (name[i] >= 'A' && name[i] <= 'F'))) {
      return false;
    }
  }
  return true;
}
static NwmError mount_nand(const char *key_path) {
  if (ready || mounted || file_open) {
    return NWM_ARGUMENT;
  }
  uint32_t keys_loaded;
  NwmError error = load_keys(key_path, &keys_loaded);
  if (error) {
    return error;
  }
  uint32_t result = SDMMC_init(SDMMC_DEV_eMMC);
  if (result != SDMMC_ERR_NONE && result != SDMMC_ERR_INITIALIZED) {
    return NWM_DEVICE;
  }
  if (!raw_read(sector_buffer, 0, 1, false)) {
    return disk_error;
  }
  error = nwm_partition(
      sector_buffer, SDMMC_getSectors(SDMMC_DEV_eMMC), &partition);
  if (error) {
    return error;
  }
  uint32_t cid[4];
  if (SDMMC_getCid(SDMMC_DEV_eMMC, cid)) {
    return NWM_DEVICE;
  }
  nwm_cid_counter(cid, nand_counter);
  memset(cid, 0, sizeof(cid));
  if (!raw_read(sector_buffer, partition.sector, 1, true)) {
    return disk_error;
  }
  error = nwm_fat_partition(sector_buffer, &partition);
  if (error) {
    return error;
  }
  ready = true;
  mounted = true;
  if (f_mount(&nand_fs, "1:", 1)) {
    return disk_error ? disk_error : NWM_FILESYSTEM;
  }

  content.keys_loaded = keys_loaded;
  return NWM_OK;
}

// Exactly one 32-hex ID0 directory is accepted. Multiple installations are
// ambiguous; do not pick a private network configuration by directory order.
static bool plain_file_open;
static NwmError open_config(void) {
  plain_file_open = true;
  DIR directory;
  if (f_opendir(&directory, "1:/data")) {
    return NWM_NOT_FOUND;
  }
  unsigned entries = 0, matches = 0;
  char path[96] = {0};
  FRESULT result = FR_OK;
  for (; entries < 64; ++entries) {
    result = f_readdir(&directory, &directory_entry);
    if (result || !directory_entry.fname[0]) {
      break;
    }
    if (!(directory_entry.fattrib & AM_DIR) ||
        strlen(directory_entry.fname) != 32) {
      continue;
    }
    bool hex_name = true;
    for (unsigned i = 0; i < 32; ++i) {
      unsigned c = (unsigned char)directory_entry.fname[i];
      hex_name &=
          (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'f');
    }
    if (hex_name) {
      ++matches;
      snprintf(path,
               sizeof(path),
               "1:/data/%.32s/sysdata/00010017/00000000",
               directory_entry.fname);
    }
  }
  FRESULT closed = f_closedir(&directory);
  if (result || closed) {
    return NWM_FILESYSTEM;
  }
  if (entries == 64 || matches > 1) {
    return NWM_AMBIGUOUS;
  }
  if (!matches || f_open(&nwm_file, path, FA_READ)) {
    return NWM_NOT_FOUND;
  }
  file_open = true;
  content.size = f_size(&nwm_file);
  if (content.size < 0x200 || content.size > SYSTEM_SAVE_MAX) {
    return NWM_ARGUMENT;
  }
  return NWM_OK;
}

static NwmError open_nwm(void) {
  plain_file_open = false;
  uint32_t keys_loaded = content.keys_loaded;
  NwmError error;
  static const char directory[] = "1:/title/00040130/00002d02/content";
  DIR dir;
  if (f_opendir(&dir, directory)) {
    return NWM_NOT_FOUND;
  }
  char path[96] = {0};
  unsigned matches = 0, entries = 0;
  FRESULT fr = FR_OK;
  for (; entries < 64; ++entries) {
    fr = f_readdir(&dir, &directory_entry);
    if (fr || !directory_entry.fname[0]) {
      break;
    }
    if (!(directory_entry.fattrib & AM_DIR) &&
        metadata_name(directory_entry.fname)) {
      ++matches;
      snprintf(
          path, sizeof(path), "%s/%.12s", directory, directory_entry.fname);
    }
  }
  FRESULT closed = f_closedir(&dir);
  if (fr || closed) {
    return disk_error ? disk_error : NWM_FILESYSTEM;
  }
  if (entries == 64 || matches > 1) {
    return NWM_AMBIGUOUS;
  }
  if (!matches) {
    return NWM_NOT_FOUND;
  }
  if (f_open(&nwm_file, path, FA_READ)) {
    return NWM_FILESYSTEM;
  }
  file_open = true;
  size_t size = f_size(&nwm_file);
  if (size > sizeof(tmd_buffer)) {
    return NWM_TMD;
  }
  UINT received = 0;
  if (f_read(&nwm_file, tmd_buffer, (UINT)size, &received) ||
      received != size) {
    return disk_error ? disk_error : NWM_IO;
  }
  error = nwm_tmd(tmd_buffer, size, &content);
  content.keys_loaded = keys_loaded;
  if (error) {
    return error;
  }
  if (f_close(&nwm_file)) {
    return NWM_FILESYSTEM;
  }
  file_open = false;
  snprintf(path,
           sizeof(path),
           "%s/%08lx.app",
           directory,
           (unsigned long)content.content_id);
  if (f_open(&nwm_file, path, FA_READ)) {
    return NWM_NOT_FOUND;
  }
  file_open = true;
  if (f_size(&nwm_file) != content.size) {
    return NWM_TMD;
  }
  if (f_read(&nwm_file, ncch_header, 512, &received) || received != 512) {
    return NWM_IO;
  }
  NwmLayout layout;
  return nwm_ncch(ncch_header, content.size, &layout);
}

// Only these calibration records are readable; no caller-supplied NAND path.
static NwmError open_calibration(bool second) {
  const char *path = second ? "1:/ro/sys/HWCAL1.dat" : "1:/ro/sys/HWCAL0.dat";
  if (f_open(&nwm_file, path, FA_READ)) {
    return NWM_NOT_FOUND;
  }
  file_open = plain_file_open = true;
  content.size = f_size(&nwm_file);
  return NWM_OK;
}

static bool shared_buffer(const void *pointer, size_t bytes) {
  uintptr_t address = (uintptr_t)pointer;
  return pointer && !(address & 31) && address >= 0x20000000u &&
         address < 0x28000000u && bytes <= 0x28000000u - address;
}
// The IPC entry validates shared address ranges before this dispatcher can
// dereference buffers. Keeping policy/IO here also permits host fault injection
// with ordinary RAM, without mapping the console's physical address space.
static uint32_t dispatch_command(const void *input,
                                 uint32_t input_size,
                                 void *output,
                                 uint32_t output_size,
                                 uint32_t operation,
                                 uint32_t offset,
                                 uint32_t section) {
  operation_start = platform_ticks();
  read_count = 0;
  disk_error = NWM_OK;
  NwmError error = NWM_OK;
  if (operation == NWM_CLOSE) {
    return close_nwm();
  }
  if (!output || !output_size || output_size > NWM_IO_MAX) {
    return NWM_ARGUMENT;
  }
  if (operation == NWM_OPEN || operation == NWM_OPEN_CONFIG ||
      operation == NWM_OPEN_CAL0 || operation == NWM_OPEN_CAL1) {
    if (output_size != sizeof(NwmContent) || !input_size ||
        input_size > NWM_KEYS_PATH_MAX || !input ||
        ((const char *)input)[input_size - 1] ||
        !nwm_key_path_valid(input, input_size - 1)) {
      return NWM_ARGUMENT;
    }
    error = mount_nand(input);
    if (!error) {
      if (operation == NWM_OPEN_CAL0 || operation == NWM_OPEN_CAL1) {
        error = open_calibration(operation == NWM_OPEN_CAL1);
      } else {
        error = operation == NWM_OPEN_CONFIG ? open_config() : open_nwm();
      }
    }
    if (!error) {
      memcpy(output, &content, sizeof(content));
    } else {
      (void)close_nwm();
    }
    return error;
  }
  if (!file_open) {
    return NWM_ARGUMENT;
  }
  if (operation == NWM_READ) {
    if (offset > content.size || output_size > content.size - offset ||
        input_size) {
      return NWM_ARGUMENT;
    }
    UINT received = 0;
    if (f_lseek(&nwm_file, offset) ||
        f_read(&nwm_file, output, output_size, &received) ||
        received != output_size) {
      return disk_error ? disk_error : NWM_IO;
    }
    return NWM_OK;
  }
  if (plain_file_open || operation != NWM_CRYPT || input_size != 512 ||
      !input || memcmp(input, ncch_header, 512) || output_size % 16 ||
      offset % 16 || (section != 1 && section != 2)) {
    return NWM_ARGUMENT;
  }
  NwmLayout layout;
  error = nwm_ncch(input, content.size, &layout);
  if (error) {
    return error;
  }
  uint32_t limit = section == 1 ? 0x400 : layout.exefs_size;
  if (offset > limit || output_size > limit - offset) {
    return NWM_ARGUMENT;
  }
  if (!layout.encrypted) {
    return NWM_OK;
  }
  // Output is in/out for this operation; acquire ARM11's flushed plaintext.
  invalidateDCacheRange(output, output_size);
  uint8_t counter[16];
  nwm_ncch_counter(input, section, counter);
  nwm_add_counter(counter, offset / 16);
  return decrypt(output, output_size, 0x2c, counter, input);
}

uint32_t nwm_native_command(const void *input,
                            uint32_t input_size,
                            void *output,
                            uint32_t output_size,
                            uint32_t operation,
                            uint32_t offset,
                            uint32_t section) {
  // CLOSE borrows no buffers. Every other operation must own the whole output
  // span; nonempty inputs must also be aligned, bounded shared RAM.
  if (operation != NWM_CLOSE &&
      (!shared_buffer(output, output_size) ||
       (input_size && !shared_buffer(input, input_size)))) {
    return NWM_ARGUMENT;
  }
  return dispatch_command(
      input, input_size, output, output_size, operation, offset, section);
}
