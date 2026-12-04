/* SPDX-License-Identifier: GPL-3.0-only */
// Real ARM9 private dispatcher with FatFs/device failures. Host allocations
// cannot occupy 3DS FCRAM: dispatch tests use its post-address-validation seam;
// the actual public entry and shared-range predicate are checked separately.
#include <assert.h>
#include <stdio.h>
#include "../../source/arm9/nwm_native.c"

static unsigned seeks, reads, closes, unmounts, opens, device_calls;
static FRESULT seek_failure, read_failure, close_failure, unmount_failure;
static FRESULT open_failure = FR_NO_FILE;
static bool short_read;
static bool calibration_open;
static unsigned calibration_slot;
static NwmError injected_disk_error;
static uint32_t clock_ticks;
uint32_t platform_ticks(void) {
  return ++clock_ticks;
}
uint32_t platform_ticks_per_ms(void) {
  return 1;
}
void invalidateDCacheRange(const void *p, size_t n) {
  (void)p;
  (void)n;
  assert(0);
}
u32 SDMMC_init(u8 device) {
  assert(device == SDMMC_DEV_eMMC);
  ++device_calls;
  return 0xffffffff;
}
u32 SDMMC_getSectors(u8 device) {
  (void)device;
  assert(0);
  return 0;
}
u32 SDMMC_getCid(u8 device, u32 out[4]) {
  (void)device;
  (void)out;
  assert(0);
  return 1;
}
u32 SDMMC_readSectors(u8 device, u32 sector, void *out, u16 count) {
  (void)device;
  (void)sector;
  (void)out;
  (void)count;
  assert(0);
  return 1;
}
FRESULT f_open(FIL *file, const TCHAR *path, BYTE mode) {
  (void)file;
  assert(mode == FA_READ);
  if (calibration_open) {
    assert(!strcmp(
        path,
        calibration_slot ? "1:/ro/sys/HWCAL1.dat" : "1:/ro/sys/HWCAL0.dat"));
    file->obj.objsize = 0x9d0;
  } else {
    assert(!strncmp(path, "0:", 2));
  }
  ++opens;
  return open_failure;
}
FRESULT f_lseek(FIL *file, FSIZE_t offset) {
  assert(file == &nwm_file && offset <= content.size);
  ++seeks;
  disk_error = injected_disk_error;
  return seek_failure;
}
FRESULT f_read(FIL *file, void *out, UINT size, UINT *received) {
  assert(file == &nwm_file);
  ++reads;
  *received = size - short_read;
  memset(out, 0x5a, *received);
  disk_error = injected_disk_error;
  return read_failure;
}
FRESULT f_close(FIL *file) {
  assert(file == &nwm_file);
  ++closes;
  return close_failure;
}
FRESULT f_mount(FATFS *fs, const TCHAR *path, BYTE immediate) {
  assert(!fs && !strcmp(path, "1:") && !immediate);
  ++unmounts;
  return unmount_failure;
}
FRESULT f_opendir(DIR *dir, const TCHAR *path) {
  (void)dir;
  (void)path;
  assert(0);
  return FR_DISK_ERR;
}
FRESULT f_readdir(DIR *dir, FILINFO *entry) {
  (void)dir;
  (void)entry;
  assert(0);
  return FR_DISK_ERR;
}
FRESULT f_closedir(DIR *dir) {
  (void)dir;
  assert(0);
  return FR_DISK_ERR;
}
static bool zero(const void *p, size_t n) {
  const uint8_t *b = p;
  for (size_t i = 0; i < n; ++i) {
    if (b[i]) {
      return false;
    }
  }
  return true;
}
static void owned_file(void) {
  ready = mounted = file_open = plain_file_open = true;
  content.size = NWM_IO_MAX + 32;
  memset(nand_counter, 0xa5, sizeof(nand_counter));
  memset(tmd_buffer, 0xa5, sizeof(tmd_buffer));
  memset(ncch_header, 0xa5, sizeof(ncch_header));
  memset(sector_buffer, 0xa5, sizeof(sector_buffer));
  seeks = reads = closes = unmounts = 0;
  seek_failure = read_failure = close_failure = unmount_failure = FR_OK;
  injected_disk_error = NWM_OK;
  short_read = false;
}
static void read_faults(void) {
  alignas(32) uint8_t output[NWM_IO_MAX];
  for (unsigned failure = 0; failure < 5; ++failure) {
    owned_file();
    if (failure == 1) {
      seek_failure = FR_DISK_ERR;
    }
    if (failure == 2) {
      read_failure = FR_DISK_ERR;
    }
    if (failure == 3) {
      short_read = true;
    }
    if (failure == 4) {
      read_failure = FR_DISK_ERR;
      injected_disk_error = NWM_AES_TIMEOUT;
    }
    NwmError expected = failure == 0   ? NWM_OK
                        : failure == 4 ? NWM_AES_TIMEOUT
                                       : NWM_IO;
    assert(dispatch_command(NULL, 0, output, sizeof(output), NWM_READ, 32, 0) ==
           expected);
    assert(seeks == 1 && reads == (failure != 1));
    assert(file_open && mounted && ready &&
           !closes);  // Caller still owns CLOSE.
    assert(nwm_native_command(NULL, 0, NULL, 0, NWM_CLOSE, 0, 0) == NWM_OK);
    assert(closes == 1 && unmounts == 1 && !file_open && !mounted && !ready);
    assert(zero(nand_counter, sizeof(nand_counter)) &&
           zero(tmd_buffer, sizeof(tmd_buffer)));
    assert(zero(ncch_header, sizeof(ncch_header)) &&
           zero(sector_buffer, sizeof(sector_buffer)));
    assert(zero(&content, sizeof(content)));
    assert(dispatch_command(NULL, 0, output, 32, NWM_READ, 0, 0) ==
           NWM_ARGUMENT);
    assert(!nwm_native_command(NULL, 0, NULL, 0, NWM_CLOSE, 0, 0));
    assert(closes == 1 && unmounts == 1);
  }
  for (unsigned failure = 0; failure < 2; ++failure) {
    owned_file();
    close_failure = failure == 0 ? FR_DISK_ERR : FR_OK;
    unmount_failure = failure == 1 ? FR_DISK_ERR : FR_OK;
    assert(nwm_native_command(NULL, 0, NULL, 0, NWM_CLOSE, 0, 0) ==
           NWM_FILESYSTEM);
    assert(closes == 1 && unmounts == 1 && !ready && !file_open && !mounted);
    assert(zero(&content, sizeof(content)));
  }
}
static void rejected_dispatch(void) {
  alignas(32) uint8_t input[512] = {0}, output[NWM_IO_MAX + 32] = {0};
  owned_file();
  assert(dispatch_command(NULL, 0, output, 33, NWM_READ, NWM_IO_MAX, 0) ==
         NWM_ARGUMENT);
  assert(dispatch_command(NULL, 0, output, 32, NWM_READ, UINT32_MAX, 0) ==
         NWM_ARGUMENT);
  assert(dispatch_command(NULL, 0, output, sizeof(output), NWM_READ, 0, 0) ==
         NWM_ARGUMENT);
  assert(dispatch_command(NULL, 0, output, 0, NWM_READ, 0, 0) == NWM_ARGUMENT);
  assert(dispatch_command(input, 1, output, 32, NWM_READ, 0, 0) ==
         NWM_ARGUMENT);
  assert(dispatch_command(NULL, 0, output, 32, 99, 0, 0) == NWM_ARGUMENT);
  assert(dispatch_command(input, 512, output, 32, NWM_CRYPT, 0, 1) ==
         NWM_ARGUMENT);
  assert(!seeks && !reads && !closes && zero(output, sizeof(output)));
  assert(!nwm_native_command(NULL, 0, NULL, 0, NWM_CLOSE, 0, 0));
  for (unsigned failure = 0; failure < 2; ++failure) {
    open_failure = failure ? FR_NO_FILE : FR_DISK_ERR;
    strcpy((char *)input, NWM_KEYS_DEFAULT);
    unsigned before = device_calls;
    assert(dispatch_command(input,
                            strlen((char *)input) + 1,
                            output,
                            sizeof(NwmContent),
                            NWM_OPEN_CONFIG,
                            0,
                            0) == (failure ? NWM_DEVICE : NWM_FILESYSTEM));
    assert(device_calls == before + failure && !file_open && !mounted &&
           !ready);
    assert(zero(key_database, sizeof(key_database)));
  }
  assert(shared_buffer((void *)0x20000000, NWM_IO_MAX));
  assert(shared_buffer((void *)0x27ffffe0, 32));
  assert(!shared_buffer((void *)0x27ffffe0, 33));
  assert(!shared_buffer((void *)0x20000001, 32));
  assert(!shared_buffer((void *)0x1fffffe0, 32));
  assert(!shared_buffer((void *)0x28000000, 32));
  assert(nwm_native_command(NULL, 0, (void *)0x20000001, 32, NWM_READ, 0, 0) ==
         NWM_ARGUMENT);
  assert(nwm_native_command(
             (void *)0x1fffffe0, 32, (void *)0x20000000, 32, NWM_OPEN, 0, 0) ==
         NWM_ARGUMENT);
}
int main(void) {
  calibration_open = true;
  for (calibration_slot = 0; calibration_slot < 2; ++calibration_slot) {
    open_failure = FR_OK;
    assert(!open_calibration(calibration_slot));
    assert(file_open && plain_file_open && content.size == 0x9d0);
    assert(!close_nwm());
    open_failure = FR_NO_FILE;
    assert(open_calibration(calibration_slot) == NWM_NOT_FOUND);
    assert(!file_open);
  }
  calibration_open = false;

  read_faults();
  rejected_dispatch();
  puts(
      "NAND private dispatcher: read/seek/short IO, close/unmount faults, "
      "range gates and cleanup PASS");
}
