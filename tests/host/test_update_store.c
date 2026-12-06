/* SPDX-License-Identifier: GPL-3.0-only */
#include "update_native.h"
#include <build_id.h>
#include "digest.h"
#include "fs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

char firmftp_loader_path[UPDATE_PATH_MAX] = "sdmc:/luma/payloads/test.firm";
static uint8_t original[4096], staged[4096], incoming[2560];
static size_t original_size, staged_size, offset;
static bool temp_exists, backup_exists, reader, published;
static unsigned calls, fail_at, short_at, publications;
static Result stat_error;
static bool directory;
static Result operation(void) {
  return ++calls == fail_at ? RES_FR_DISK_ERR : 0;
}
Result fStat(const char *path, FILINFO *info) {
  memset(info, 0, sizeof(*info));
  info->fattrib = directory ? AM_DIR : 0;
  if (stat_error) {
    return stat_error;
  }
  if (strstr(path, ".update-bak")) {
    return backup_exists ? RES_OK : RES_FR_NO_FILE;
  }
  if (!strcmp(path, UPDATE_FALLBACK_PATH)) {
    return published ? RES_OK : RES_FR_NO_FILE;
  }
  return original_size ? RES_OK : RES_FR_NO_FILE;
}
Result fOpen(FHandle *handle, const char *path, u8 mode) {
  Result code = operation();
  if (code) {
    return code;
  }
  reader = !!(mode & FA_READ);
  offset = 0;
  if (strstr(path, ".update-tmp")) {
    if (!reader) {
      if (temp_exists) {
        return RES_FR_EXIST;
      }
      temp_exists = true;
      staged_size = 0;
    }
    *handle = 2;
  } else {
    assert(!strcmp(path, firmftp_loader_path) && reader);
    *handle = 1;
  }
  return 0;
}
u32 fSize(FHandle handle) {
  return handle == 1 ? original_size : staged_size;
}
Result fRead(FHandle handle, void *buffer, u32 bytes, u32 *received) {
  Result code = operation();
  *received = 0;
  if (code) {
    return code;
  }
  size_t size = handle == 1 ? original_size : staged_size;
  assert(offset + bytes <= size);
  *received = bytes - (calls == short_at ? 1 : 0);
  memcpy(buffer, (handle == 1 ? original : staged) + offset, *received);
  offset += *received;
  return 0;
}
Result fWrite(FHandle handle, const void *buffer, u32 bytes, u32 *written) {
  assert(handle == 2 && !reader && staged_size + bytes <= sizeof(staged));
  Result code = operation();
  *written = 0;
  if (code) {
    return code;
  }
  *written = bytes - (calls == short_at ? 1 : 0);
  memcpy(staged + staged_size, buffer, *written);
  staged_size += *written;
  return 0;
}
Result fSync(FHandle handle) {
  assert(handle == 2);
  return operation();
}
Result fClose(FHandle handle) {
  assert(handle == 1 || handle == 2);
  return operation();
}
Result fUnlink(const char *path) {
  assert(strstr(path, ".update-tmp"));
  temp_exists = false;
  return 0;
}
Result fReplace(const char *temporary,
                const char *destination,
                const char *backup) {
  assert(strstr(temporary, ".update-tmp") &&
         (!strcmp(destination, firmftp_loader_path) ||
          !strcmp(destination, UPDATE_FALLBACK_PATH)) &&
         strstr(backup, ".update-bak"));
  ++publications;
  Result code = operation();
  if (code) {
    return code;
  }
  memcpy(original, staged, staged_size);
  original_size = staged_size;
  temp_exists = false;
  published = true;
  return 0;
}
static void word(uint8_t *p, uint32_t v) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = v >> (8 * i);
  }
}
static UpdateManifest manifest;
static void reset(void) {
  calls = publications = 0;
  stat_error = 0;
  directory = false;
  temp_exists = backup_exists = published = false;
  original_size = 512;
  memset(original, 0, sizeof(original));
  memcpy(original, "FIRM", 4);
  memcpy(original + 128, FIRMFTP_BUILD_ID, sizeof(FIRMFTP_BUILD_ID));
}
int main(void) {
  memcpy(incoming, "FIRM", 4);
  uint32_t addresses[] = {0x08000040, 0x1ff89000, 0x1ff00000, 0x27f00000};
  word(incoming + 8, addresses[1]);
  word(incoming + 12, addresses[0]);
  for (unsigned i = 0; i < 4; ++i) {
    uint8_t *s = incoming + 64 + 48 * i;
    word(s, 512 + 512 * i);
    word(s + 4, addresses[i]);
    word(s + 8, 512);
    word(s + 12, 2);
    assert(sha256_hash(incoming + 512 + 512 * i, 512, s + 16));
  }
  manifest.size = sizeof(incoming);
  assert(sha256_hash(incoming, sizeof(incoming), manifest.sha256));
  reset();
  assert(!update_install_native(incoming, sizeof(incoming), &manifest, false));
  assert(published && !memcmp(original, incoming, sizeof(incoming)));
  unsigned steps = calls;
  for (unsigned i = 1; i <= steps; ++i) {
    reset();
    fail_at = i;
    assert(update_install_native(incoming, sizeof(incoming), &manifest, false));
    assert(!published &&
           !memcmp(original + 128, FIRMFTP_BUILD_ID, sizeof(FIRMFTP_BUILD_ID)));
  }
  fail_at = 0;
  for (unsigned i = 1; i < steps; ++i) {
    reset();
    short_at = i;
    uint32_t code =
        update_install_native(incoming, sizeof(incoming), &manifest, false);
    if (code) {
      assert(!published);
    }
  }
  short_at = 0;
  reset();
  temp_exists = true;
  assert(update_install_native(incoming, sizeof(incoming), &manifest, false) ==
             RES_FR_EXIST &&
         !published && temp_exists);
  reset();
  backup_exists = true;
  assert(update_install_native(incoming, sizeof(incoming), &manifest, false) ==
             RES_FR_EXIST &&
         !calls);
  reset();
  memset(original + 128, 0, sizeof(FIRMFTP_BUILD_ID));
  assert(update_install_native(incoming, sizeof(incoming), &manifest, false) &&
         !temp_exists && !publications);
  reset();
  char target[UPDATE_PATH_MAX];
  assert(!update_target_native(target));
  stat_error = RES_FR_DISK_ERR;
  assert(update_target_native(target) == RES_FR_DISK_ERR);
  stat_error = 0;
  directory = true;
  assert(update_target_native(target) == UPDATE_PATH_FALLBACK);
  directory = false;
  original_size = 0;
  assert(update_target_native(target) == UPDATE_PATH_FALLBACK);
  strcpy(firmftp_loader_path, "nand:/invalid.firm");
  assert(update_target_native(target) == UPDATE_PATH_FALLBACK);
  assert(!update_install_native(incoming, sizeof(incoming), &manifest, true));
  assert(published);
  directory = true;
  assert(update_install_native(incoming, sizeof(incoming), &manifest, true) ==
         RES_FR_DENIED);
  directory = false;
  assert(!update_install_native(incoming, sizeof(incoming), &manifest, true));
  reset();
  incoming[1500] ^= 1;
  assert(update_install_native(incoming, sizeof(incoming), &manifest, false) &&
         !calls);
  puts(
      "Update storage: short I/O, per-step failures, identity, leftovers, "
      "sync/readback before publication PASS");
}
