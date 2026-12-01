/* SPDX-License-Identifier: GPL-3.0-only */
// Actual ARM11 loader with bounded host filesystem/PXI adapters. These do not
// simulate the AES peripheral or constitute evidence of physical NAND access.
#include <assert.h>
#include <stdlib.h>
static void *test_aligned_alloc(size_t alignment, size_t size);
static void test_heap_free(void *pointer);
#define aligned_alloc test_aligned_alloc
#define free test_heap_free
#include "../../source/arm11/radio_firmware.c"
#undef aligned_alloc
#undef free

static uint8_t module_fixture[0xe000];
static void *allocation[2];
static size_t allocation_size[2];
static unsigned sd_members, nand_opens, nand_closes, nand_reads, nand_decrypts,
    frees;
static bool pending, cancel_read, corrupt_hash, fail_open, encrypted;
static u32 result;
static uint32_t selected_file;
static bool cancelling;
static unsigned progress_count;

static void put32(uint8_t *p, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(value >> (8 * i));
  }
}
static void prepare(void) {
  memset(module_fixture, 0, sizeof(module_fixture));
  uint8_t *m = module_fixture, *code = m + 0xc00;
  memcpy(m + 0x100, "NCCH", 4);
  put32(m + 0x104, sizeof(module_fixture) / 512);
  put32(m + 0x118, 0x2d02);
  put32(m + 0x11c, 0x00040130);
  put32(m + 0x180, 0x400);
  m[0x18f] = encrypted ? 0 : 4;
  put32(m + 0x1a0, 5);
  put32(m + 0x1a4, (sizeof(module_fixture) - 0xa00) / 512);
  put32(m + 0x1a8, 1);
  put32(m + 0x210, 0x100000);
  memcpy(m + 0x400, m + 0x118, 8);
  memcpy(m + 0xa00, ".code", 5);
  put32(m + 0xa0c, 0xc000);
  put32(code, 0x524c00);
  put32(code + 4, 0x3ed);
  put32(code + 0x28, 0x53fe18);
  put32(code + 0x34, 0x527000);
  const unsigned starts[] = {128, 4096, 1024, 2048},
                 slots[] = {0x20, 0x10, 0x2c, 0x38};
  const RadioProfile *profile = radio_profile();
  for (unsigned i = 0; i < 4; ++i) {
    unsigned size = profile->blobs[i].size;
    put32(code + slots[i], 0x100000 + starts[i] + size);
    put32(code + slots[i] + 4, 0x100000 + starts[i]);
    memset(code + starts[i], 'Q', size);
  }
  code[4096] = 0xff;
  nwm_hash(m + 0x200, 0x400, m + 0x160);
  nwm_hash(code, 0xc000, m + 0xa00 + 0x1e0);
  nwm_hash(m + 0xa00, 512, m + 0x1c0);
  nand_opens = nand_closes = nand_reads = nand_decrypts = frees =
      progress_count = 0;
  pending = cancelling = false;
}
void wifi_secret_clear(void *buffer, size_t bytes) {
  memset(buffer, 0, bytes);
}

static void *test_aligned_alloc(size_t alignment, size_t size) {
  assert(alignment == 32 && size % alignment == 0);
  void *p = NULL;
  assert(!posix_memalign(&p, alignment, size));
  for (unsigned i = 0; i < 2; ++i) {
    if (!allocation[i]) {
      allocation[i] = p;
      allocation_size[i] = size;
      return p;
    }
  }
  abort();
}
static void test_heap_free(void *p) {
  assert(!pending);
  for (unsigned i = 0; i < 2; ++i) {
    if (allocation[i] == p) {
      // Temporary module/code inputs are erased before release on every path.
      for (size_t j = 0; j < allocation_size[i]; ++j) {
        assert(!((uint8_t *)p)[j]);
      }
      allocation[i] = NULL;
      free(p);
      ++frees;
      return;
    }
  }
  abort();
}
static void *restore_pointer(u32 address) {
  if (address == (u32)key_path_buffer) {
    return key_path_buffer;
  }
  if (address == (u32)&nand_content) {
    return &nand_content;
  }
  for (unsigned i = 0; i < 2; ++i) {
    if (allocation[i]) {
      u32 offset = address - (u32)allocation[i];
      if (offset < allocation_size[i]) {
        return (uint8_t *)allocation[i] + offset;
      }
    }
  }
  assert(!address);
  return NULL;
}
bool PXI_beginCmd(u32 command, const u32 *args, u32 count) {
  assert(!pending && command == IPC_CMD9_NWM && count == 7);
  pending = true;
  void *output = restore_pointer(args[2]);
  result = 0;
  switch (args[4]) {
    case NWM_OPEN: {
      ++nand_opens;
      assert(args[3] == sizeof(NwmContent));
      assert(args[1] == strlen("sd:/custom/keys.bin") + 1);
      assert(!strcmp(restore_pointer(args[0]), "sd:/custom/keys.bin"));
      if (fail_open) {
        result = NWM_NOT_FOUND;
        break;
      }
      NwmContent *info = output;
      memset(info, 0, sizeof(*info));
      info->size = sizeof(module_fixture);
      info->title_version = 11264;
      nwm_hash(module_fixture, sizeof(module_fixture), info->content_hash);
      if (corrupt_hash) {
        info->content_hash[0] ^= 1;
      }
      break;
    }
    case NWM_READ:
      ++nand_reads;
      assert(args[3] <= NWM_IO_MAX &&
             args[5] + args[3] <= sizeof(module_fixture));
      memcpy(output, module_fixture + args[5], args[3]);
      if (cancel_read) {
        cancelling = true;
      }
      break;
    case NWM_CRYPT:
      ++nand_decrypts;
      assert(args[1] == 512 && args[3] % 16 == 0 &&
             (args[6] == 1 || args[6] == 2));
      assert(restore_pointer(args[0]) == allocation[0]);
      // A fake identity transform exercises dispatch/ownership only.
      break;
    case NWM_CLOSE:
      ++nand_closes;
      assert(!args[3]);
      break;
    default:
      abort();
  }
  return true;
}
bool PXI_pollCmd(u32 *out) {
  assert(pending);
  static bool waited;
  if (!waited) {
    waited = true;
    return false;
  }
  waited = false;
  pending = false;
  *out = result;
  return true;
}
void platform_fault(const char *reason) {
  fprintf(stderr, "Unexpected fault: %s\n", reason);
  abort();
}
static bool cancel(void) {
  return cancelling;
}
static void progress(const char *name) {
  assert(name && *name);
  ++progress_count;
}
static unsigned file_index(const char *path) {
  for (unsigned i = 0; i < 4; ++i) {
    if (strstr(path, radio_profile()->blobs[i].name)) {
      return i;
    }
  }
  abort();
}
Result fStat(const char *path, FILINFO *info) {
  memset(info, 0, sizeof(*info));
  return (sd_members & (1u << file_index(path))) ? 0 : RES_FR_NO_FILE;
}
Result fOpen(FHandle *handle, const char *path, u8 mode) {
  assert(mode == (FA_READ | FA_OPEN_EXISTING));
  selected_file = file_index(path);
  *handle = 1;
  return (sd_members & (1u << selected_file)) ? 0 : RES_FR_NO_FILE;
}
u32 fSize(FHandle handle) {
  assert(handle == 1);
  return radio_profile()->blobs[selected_file].size;
}
Result fRead(FHandle handle, void *out, u32 bytes, u32 *received) {
  assert(handle == 1);
  memset(out, 'Q', bytes);
  if (selected_file == 1) {
    ((uint8_t *)out)[0] = 0xff;
  }
  *received = bytes;
  return 0;
}
Result fClose(FHandle handle) {
  assert(handle == 1);
  return 0;
}
int main(void) {
  RadioFirmware firmware;
  uint8_t failed;
  prepare();
  sd_members = 15;
  assert(!radio_load_native(
             &firmware, "sd:/custom/keys.bin", &failed, cancel, progress) &&
         !firmware.from_nand && !nand_opens);
  sd_members = 1;
  assert(radio_load_native(
             &firmware, "sd:/custom/keys.bin", &failed, cancel, progress) ==
             RES_FR_NO_FILE &&
         !nand_opens && failed == 1);
  sd_members = 0;
  prepare();
  assert(!radio_load_native(
      &firmware, "sd:/custom/keys.bin", &failed, cancel, progress));
  assert(firmware.from_nand && firmware.nwm_version == 11264 &&
         nand_opens == 1 && nand_closes == 1 && nand_reads > 1 && frees == 1);
  assert(firmware.size[1] == 42475 && firmware.data[1][0] == 0xff &&
         progress_count == 6);
  corrupt_hash = true;
  prepare();
  assert(radio_load_native(
             &firmware, "sd:/custom/keys.bin", &failed, cancel, progress) ==
             NWM_CONTENT_HASH &&
         nand_closes == 1 && frees == 1 && !firmware.data[0]);
  corrupt_hash = false;
  cancel_read = true;
  prepare();
  assert(radio_load_native(
             &firmware, "sd:/custom/keys.bin", &failed, cancel, progress) ==
             NWM_CANCELLED &&
         nand_closes == 1 && frees == 1 && !pending);
  cancel_read = false;
  fail_open = true;
  prepare();
  assert(radio_load_native(
             &firmware, "sd:/custom/keys.bin", &failed, cancel, progress) ==
             NWM_NOT_FOUND &&
         nand_closes == 1 && !frees);
  fail_open = false;
  encrypted = true;
  prepare();
  assert(!radio_load_native(
             &firmware, "sd:/custom/keys.bin", &failed, cancel, progress) &&
         nand_decrypts > 1 && nand_closes == 1);
  puts(
      "NWM native loader: SD precedence/partial override, chunked private IPC, "
      "section dispatch, hash failure, cancellation drain and wipe/free "
      "cleanup PASS");
}
