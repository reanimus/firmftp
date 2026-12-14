/* SPDX-License-Identifier: GPL-3.0-only */
#include "ipc_validate.h"
#include "ipc_handler.h"
#include "ipc_timeout.h"
#include "fs.h"
#include "nwm.h"
#include "storage_space.h"
#include "settings.h"
uint32_t settings_save_native(const SettingsRequest *values) {
  (void)values;
  return 0;
}
#include "debug.h"
#include "drivers/cache.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned storage_calls, invalidations, flushes, random_calls;
static bool removed;
bool sd_eject_poll(void) {
  return removed;
}
static bool trace_enabled;
static char cache_order[16];
static unsigned cache_steps;
static uint32_t dispatched[7];
static Result operation_result;
static void trace(char step) {
  if (trace_enabled) {
    assert(cache_steps + 1 < sizeof(cache_order));
    cache_order[cache_steps++] = step;
    cache_order[cache_steps] = 0;
  }
}
Result fMount(FsDrive drive) {
  ++storage_calls;
  return RES_OK;
}
Result fUnmount(FsDrive drive) {
  ++storage_calls;
  return RES_OK;
}
Result fGetFree(FsDrive drive, u64 *const size) {
  ++storage_calls;
  return RES_OK;
}
uint32_t firmftp_filesystem_space(StorageSpace *space) {
  ++storage_calls;
  return RES_OK;
}
Result fOpen(FHandle *const hOut, const char *const path, u8 mode) {
  ++storage_calls;
  return RES_OK;
}
Result fRead(FHandle h, void *const buf, u32 size, u32 *const bytesRead) {
  ++storage_calls;
  return RES_OK;
}
Result fWrite(FHandle handle, const void *buffer, u32 bytes, u32 *written) {
  ++storage_calls;
  trace('W');
  dispatched[0] = (uint32_t)(uintptr_t)buffer;
  dispatched[1] = bytes;
  dispatched[2] = (uint32_t)(uintptr_t)written;
  dispatched[3] = handle;
  return operation_result;
}
Result fSync(FHandle h) {
  ++storage_calls;
  return RES_OK;
}
Result fLseek(FHandle h, u32 off) {
  ++storage_calls;
  return RES_OK;
}
Result fTell(FHandle h) {
  ++storage_calls;
  return RES_OK;
}
Result fSize(FHandle h) {
  ++storage_calls;
  return RES_OK;
}
Result fClose(FHandle h) {
  ++storage_calls;
  return RES_OK;
}
Result fStat(const char *const path, FILINFO *const fi) {
  ++storage_calls;
  return RES_OK;
}
Result fChdir(const char *const path) {
  ++storage_calls;
  return RES_OK;
}
Result fOpenDir(DHandle *const hOut, const char *const path) {
  ++storage_calls;
  return RES_OK;
}
Result fReadDir(DHandle h, FILINFO *const fi, u32 num, u32 *const entriesRead) {
  ++storage_calls;
  return RES_OK;
}
Result fCloseDir(DHandle h) {
  ++storage_calls;
  return RES_OK;
}
Result fMkdir(const char *const path) {
  ++storage_calls;
  return RES_OK;
}
Result fOpenUpload(FHandle *handle, const char *path, u32 offset) {
  ++storage_calls;
  return RES_OK;
}
Result fTruncate(FHandle handle) {
  ++storage_calls;
  return RES_OK;
}
Result fUtime(const char *path, u32 timestamp) {
  ++storage_calls;
  return RES_OK;
}
Result fRename(const char *const old, const char *const _new) {
  ++storage_calls;
  return RES_OK;
}
Result fUnlink(const char *const path) {
  ++storage_calls;
  return RES_OK;
}
Result fRemove(const char *path, bool directory) {
  ++storage_calls;
  return RES_OK;
}
Result fReplace(const char *temporary,
                const char *destination,
                const char *backup) {
  ++storage_calls;
  return RES_OK;
}
void fsDeinit(void) {
  ++storage_calls;
}
u32 firmftp_set_clock(u32 address) {
  ++storage_calls;
  return RES_OK;
}
u32 nwm_native_command(const void *input,
                       u32 input_size,
                       void *output,
                       u32 output_size,
                       u32 operation,
                       u32 offset,
                       u32 section) {
  ++storage_calls;
  trace('N');
  dispatched[0] = (uint32_t)(uintptr_t)input;
  dispatched[1] = input_size;
  dispatched[2] = (uint32_t)(uintptr_t)output;
  dispatched[3] = output_size;
  dispatched[4] = operation;
  dispatched[5] = offset;
  dispatched[6] = section;
  return operation_result;
}
u32 PRNG_GetSeed(void) {
  ++random_calls;
  return 1;
}
u32 PRNG_GetRand0(void) {
  ++random_calls;
  return 2;
}
u32 PRNG_GetRand1(void) {
  ++random_calls;
  return 3;
}
void invalidateDCacheRange(const void *pointer, size_t bytes) {
  ++invalidations;
  trace('I');
}
void flushDCacheRange(const void *pointer, size_t bytes) {
  ++flushes;
  trace('F');
}
_Noreturn void panic(void) {
  abort();
}
static bool reject_path_contents;
static bool checked_paths(uint32_t command, const uint32_t *arguments) {
  if (reject_path_contents) {
    // Host cannot dereference a console physical address. Inject the result of
    // the separately tested bounded string check, after send invalidation.
    assert(invalidations == 1 && !storage_calls && !flushes);
    return false;
  }
  return firmftp_ipc_paths_valid(command, arguments);
}
#define firmftp_ipc_paths_valid checked_paths
#include "../../source/arm9/ipc_dispatch.c"
#include "../../libraries/libn3ds/source/arm9/ipc_handler.c"
#undef firmftp_ipc_paths_valid

static void rejected(uint32_t command, const uint32_t *args) {
  storage_calls = invalidations = flushes = random_calls = 0;
  assert(IPC_handleCmd(command, args) == RES_INVALID_ARG);
  assert(!storage_calls && !invalidations && !flushes && !random_calls);
}
// Independent literal word vectors pin the wire ABI. Receiver stubs verify
// dispatch values and cache ordering without dereferencing console addresses.
static void argument_layout(void) {
  uint32_t words[FIRMFTP_IPC_WORDS(IPC_CMD9_NWM)] = {0};
  const uint32_t expected[] = {
      0x20000100, 512, 0x20001000, 1024, NWM_CRYPT, 0x1230, 2};
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_NWM) == 7);
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_FREAD_DIR) == 6);
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_FREPLACE) == 6);
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_PREPARE_POWER) == 0);
  ipc_set_buffer(words, 0, (void *)(uintptr_t)expected[0], expected[1]);
  ipc_set_buffer(words, 1, (void *)(uintptr_t)expected[2], expected[3]);
  ipc_set_parameter(words, IPC_CMD9_NWM, 0, NWM_CRYPT);
  ipc_set_parameter(words, IPC_CMD9_NWM, 1, 0x1230);
  ipc_set_parameter(words, IPC_CMD9_NWM, 2, 2);
  assert(!memcmp(words, expected, sizeof(expected)));
  trace_enabled = true;
  operation_result = RES_FR_DISK_ERR;
  assert(IPC_handleCmd(IPC_CMD9_NWM, words) == RES_FR_DISK_ERR);
  assert(!memcmp(dispatched, expected, sizeof(expected)));
  assert(!strcmp(cache_order, "INF"));

  // The same two descriptors precede the file handle for WRITE. Failed I/O
  // must still publish the returned count before the transaction reply.
  memset(words, 0, sizeof(words));
  ipc_set_buffer(words, 0, (void *)(uintptr_t)0x20000100, 117);
  ipc_set_buffer(words, 1, (void *)(uintptr_t)0x20001000, 32);
  ipc_set_parameter(words, IPC_CMD9_FWRITE, 0, 42);
  const uint32_t write_words[] = {0x20000100, 117, 0x20001000, 32, 42};
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_FWRITE) == 5);
  assert(!memcmp(words, write_words, sizeof(write_words)));
  cache_steps = 0;
  assert(IPC_handleCmd(IPC_CMD9_FWRITE, words) == RES_FR_DISK_ERR);
  const uint32_t write_call[] = {0x20000100, 117, 0x20001000, 42};
  assert(!memcmp(dispatched, write_call, sizeof(write_call)));
  assert(!strcmp(cache_order, "IWF"));
  operation_result = RES_OK;
  trace_enabled = false;
  storage_calls = invalidations = flushes = random_calls = 0;
}

int main(void) {
  argument_layout();
  uint32_t path_words[] = {0x20000100, UPDATE_PATH_MAX};
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_UPDATE_PATH) == 2);
  assert(firmftp_ipc_valid(IPC_CMD9_UPDATE_PATH, path_words));
  path_words[1]--;
  rejected(IPC_CMD9_UPDATE_PATH, path_words);
  path_words[1]++;
  path_words[0]++;
  rejected(IPC_CMD9_UPDATE_PATH, path_words);
  uint32_t update_words[] = {
      0x20000100, sizeof(UpdateManifest), 0x20200000, 512, 0x20000200, 32};
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_UPDATE_INSTALL) == 6);
  assert(firmftp_ipc_valid(IPC_CMD9_UPDATE_INSTALL, update_words));
  for (unsigned descriptor = 0; descriptor < 3; ++descriptor) {
    update_words[2 * descriptor]++;
    rejected(IPC_CMD9_UPDATE_INSTALL, update_words);
    update_words[2 * descriptor]--;
    update_words[2 * descriptor + 1]++;
    rejected(IPC_CMD9_UPDATE_INSTALL, update_words);
    update_words[2 * descriptor + 1]--;
  }
  update_words[3] = UPDATE_IMAGE_MAX;
  assert(firmftp_ipc_valid(IPC_CMD9_UPDATE_INSTALL, update_words));
  update_words[3] += 512;
  rejected(IPC_CMD9_UPDATE_INSTALL, update_words);
  update_words[3] = 0;
  rejected(IPC_CMD9_UPDATE_INSTALL, update_words);
  update_words[2] = 0x27ffffe0;
  update_words[3] = 512;
  rejected(IPC_CMD9_UPDATE_INSTALL, update_words);
  uint32_t screenshot_words[] = {0x20200000, SCREENSHOT_MAX_BYTES};
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_SCREENSHOT_SAVE) == 2);
  assert(firmftp_ipc_valid(IPC_CMD9_SCREENSHOT_SAVE, screenshot_words));
  screenshot_words[1]++;
  rejected(IPC_CMD9_SCREENSHOT_SAVE, screenshot_words);
  screenshot_words[1] = 0;
  rejected(IPC_CMD9_SCREENSHOT_SAVE, screenshot_words);
  screenshot_words[1] = 577123;
  screenshot_words[0]++;
  rejected(IPC_CMD9_SCREENSHOT_SAVE, screenshot_words);
  screenshot_words[0] = 0x27ffffe0;
  rejected(IPC_CMD9_SCREENSHOT_SAVE, screenshot_words);
  uint32_t settings_words[] = {
      0x20000100, sizeof(SettingsRequest), 0x20000200, 32};
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_SETTINGS_SAVE) == 4);
  assert(firmftp_ipc_valid(IPC_CMD9_SETTINGS_SAVE, settings_words));
  settings_words[1] = 31;
  rejected(IPC_CMD9_SETTINGS_SAVE, settings_words);
  settings_words[1] = sizeof(SettingsRequest);
  settings_words[2] += 4;
  rejected(IPC_CMD9_SETTINGS_SAVE, settings_words);
  settings_words[2] -= 4;
  settings_words[3] = 64;
  rejected(IPC_CMD9_SETTINGS_SAVE, settings_words);
  uint32_t space_words[] = {0x20000100, 32};
  assert(FIRMFTP_IPC_WORDS(IPC_CMD9_FSPACE) == 2);
  assert(IPC_handleCmd(IPC_CMD9_FSPACE, space_words) == RES_OK);
  assert(storage_calls == 1 && flushes == 1 && !invalidations);
  space_words[0] += 8;
  rejected(IPC_CMD9_FSPACE, space_words);
  space_words[0] -= 8;
  space_words[1] = 31;
  rejected(IPC_CMD9_FSPACE, space_words);
  space_words[1] = 64;
  rejected(IPC_CMD9_FSPACE, space_words);
  space_words[1] = 32;
  rejected(IPC_CMD9_FSPACE | IPC_CMD_RESP_FLAG, space_words);
  const uint32_t long_commands[] = {IPC_CMD9_UPDATE_INSTALL,
                                    IPC_CMD9_SCREENSHOT_SAVE,
                                    IPC_CMD9_SETTINGS_SAVE,
                                    IPC_CMD9_FGETFREE,
                                    IPC_CMD9_FOPEN,
                                    IPC_CMD9_FLSEEK,
                                    IPC_CMD9_FUNLINK,
                                    IPC_CMD9_FREMOVE,
                                    IPC_CMD9_FREPLACE,
                                    IPC_CMD9_FUPLOAD_OPEN,
                                    IPC_CMD9_FTRUNCATE};
  for (unsigned i = 0; i < sizeof(long_commands) / sizeof(*long_commands);
       ++i) {
    assert(firmftp_ipc_timeout_ms(long_commands[i]) == 600000);
    assert(firmftp_ipc_timeout_ms(long_commands[i] | IPC_CMD_RESP_FLAG) ==
           5000);
  }
  const uint32_t short_commands[] = {IPC_CMD9_UPDATE_PATH,
                                     IPC_CMD9_FREAD,
                                     IPC_CMD9_FWRITE,
                                     IPC_CMD9_FSTAT,
                                     IPC_CMD9_FSYNC,
                                     IPC_CMD9_FCLOSE,
                                     IPC_CMD9_PRNG_GET_SEED,
                                     IPC_CMD9_NWM,
                                     IPC_CMD9_PREPARE_POWER,
                                     UINT32_MAX};
  for (unsigned i = 0; i < sizeof(short_commands) / sizeof(*short_commands);
       ++i) {
    assert(firmftp_ipc_timeout_ms(short_commands[i]) == 5000);
  }
  // The native unsigned tick subtraction remains safe across wrap. The
  // ten-minute duration fits both ARM9 (/1024) and ARM11 (/256) counters.
  const uint32_t rates[] = {66, 524};
  for (unsigned i = 0; i < sizeof(rates) / sizeof(*rates); ++i) {
    uint64_t wide = (uint64_t)STORAGE_CHAIN_TIMEOUT_MS * rates[i];
    assert(wide < UINT32_MAX / 2);
    uint32_t duration = (uint32_t)wide, start = UINT32_MAX - 100;
    uint32_t before = start + duration - 1, at = start + duration;
    assert((uint32_t)(before - start) < duration);
    assert((uint32_t)(at - start) >= duration);
  }
  uint32_t args[14] = {0x20000000, 1024, 0x20001000, 32, 0, 1};
  assert(firmftp_ipc_valid(IPC_CMD9_FREAD, args));
  assert(IPC_handleCmd(IPC_CMD9_FREAD, args) == RES_OK && storage_calls == 1 &&
         flushes == 2);
  for (unsigned bit = 0; bit < 8; ++bit) {
    rejected(IPC_CMD9_FREAD ^ (1u << bit), args);
  }
  rejected(IPC_CMD9_FREAD | IPC_CMD_RESP_FLAG, args);
  rejected(IPC_CMD9_FREAD | 0x10000u, args);
  rejected(IPC_CMD9_PREPARE_GBA, args);
  rejected(0xffffffff, args);
  rejected(IPC_CMD9_FREAD, NULL);
  const uint32_t bad_addresses[] = {0,
                                    0x08000000,
                                    0x10000000,
                                    0x1ff00000,
                                    0x1ff7ffff,
                                    0x1fffffff,
                                    0x27ffffff,
                                    0x28000000,
                                    0xfffffff0};
  for (unsigned i = 0; i < sizeof(bad_addresses) / sizeof(*bad_addresses);
       ++i) {
    args[0] = bad_addresses[i];
    rejected(IPC_CMD9_FREAD, args);
    // Validate send descriptors before invalidate, too.
    rejected(IPC_CMD9_FWRITE, args);
  }
  args[0] = 0x20000000;
  args[1] = 0xffffffff;
  rejected(IPC_CMD9_FREAD, args);
  args[1] = 1024;
  args[2] = 0x08000000;
  rejected(IPC_CMD9_FREAD, args);
  args[2] = 0x20001001;
  rejected(IPC_CMD9_FREAD, args);
  args[2] = 0x20001000;
  args[3] = 3;
  rejected(IPC_CMD9_FREAD, args);
  args[3] = 32;
  args[1] = sizeof(FILINFO);
  args[5] = 1;
  assert(IPC_handleCmd(IPC_CMD9_FREAD_DIR, args) == RES_OK);
  args[5] = 2;
  rejected(IPC_CMD9_FREAD_DIR, args);
  args[5] = 0xffffffff;
  rejected(IPC_CMD9_FREAD_DIR, args);
  args[5] = 1;
  args[1] = sizeof(FILINFO) - 1;
  rejected(IPC_CMD9_FREAD_DIR, args);
  args[1] = 32;
  args[3] = sizeof(FILINFO) - 1;
  rejected(IPC_CMD9_FSTAT, args);
  args[3] = 32;
  args[1] = 0;
  rejected(IPC_CMD9_FOPEN, args);
  args[1] = 2049;
  rejected(IPC_CMD9_FOPEN, args);
  args[1] = 32;
  assert(firmftp_ipc_valid(IPC_CMD9_FOPEN, args));
  assert(firmftp_ipc_valid(IPC_CMD9_FOPEN_DIR, args));
  assert(firmftp_ipc_valid(IPC_CMD9_FUPLOAD_OPEN, args));
  storage_calls = invalidations = flushes = 0;
  reject_path_contents = true;
  assert(IPC_handleCmd(IPC_CMD9_FOPEN, args) == RES_INVALID_ARG);
  assert(invalidations == 1 && !storage_calls && !flushes);
  reject_path_contents = false;
  args[0] = 0x1ffffffc;
  args[1] = 4;
  assert(firmftp_ipc_valid(IPC_CMD9_PRNG_GET_RAND0, args));
  args[1] = 5;
  rejected(IPC_CMD9_PRNG_GET_RAND0, args);
  args[0] = 0x27ffffe0;
  args[1] = 32;
  assert(firmftp_ipc_valid(IPC_CMD9_PRNG_GET_RAND1, args));
  args[1] = 33;
  rejected(IPC_CMD9_PRNG_GET_RAND1, args);
  args[0] = 0x201fffe0;
  assert(firmftp_ipc_valid(IPC_CMD9_FCLOCK, args));
  args[0] += 32;
  rejected(IPC_CMD9_FCLOCK, args);
  memset(args, 0, sizeof(args));
  args[4] = NWM_CLOSE;
  assert(IPC_handleCmd(IPC_CMD9_NWM, args) == RES_OK);
  args[2] = 0x21000000;
  args[3] = NWM_IO_MAX;
  args[4] = NWM_READ;
  assert(firmftp_ipc_valid(IPC_CMD9_NWM, args));
  ++args[3];
  rejected(IPC_CMD9_NWM, args);
  assert(IPC_handleCmd(IPC_CMD9_PREPARE_POWER, NULL) == RES_OK);
  removed = true;
  unsigned before_ejection = storage_calls;
  memset(args, 0, sizeof(args));
  assert(IPC_handleCmd(IPC_CMD9_FCLOSE, args) == RES_SD_CARD_REMOVED);
  assert(IPC_handleCmd(IPC_CMD9_FUNMOUNT, args) == RES_SD_CARD_REMOVED);
  assert(IPC_handleCmd(IPC_CMD9_PREPARE_POWER, NULL) == RES_OK);
  assert(storage_calls == before_ejection);
  // The post-invalidate bounded string check never scans beyond its descriptor.
  const char path[] = "sdmc:/ftp";
  assert(firmftp_ipc_string_valid(path, sizeof(path)));
  assert(!firmftp_ipc_string_valid(path, sizeof(path) - 1));
  assert(!firmftp_ipc_string_valid(NULL, 1));
  assert(!firmftp_ipc_string_valid(path, 0));
  assert(!firmftp_ipc_string_valid(path, 2049));
  puts(
      "ARM9 IPC: command shapes, ranges, sizes, directory counts, paths and "
      "rejection before side effects passed");
}

char firmftp_loader_path[UPDATE_PATH_MAX];
uint32_t update_target_native(char output[UPDATE_PATH_MAX]) {
  output[0] = 0;
  return UPDATE_PATH_FALLBACK;
}
uint32_t update_install_native(const void *image,
                               size_t size,
                               const UpdateManifest *manifest,
                               bool fallback) {
  (void)image;
  (void)size;
  (void)manifest;
  (void)fallback;
  return RES_INVALID_ARG;
}

uint32_t screenshot_save_native(const uint8_t *png, uint32_t size) {
  (void)png;
  (void)size;
  abort();
}
