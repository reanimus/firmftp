/* SPDX-License-Identifier: GPL-3.0-only */
#include "settings.h"
#include "fs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Inject errors at the native filesystem boundary; the production save
// transaction must never publish partial/unsynchronized data or lose old data.
static const char initial[] =
    "schema=firmftp-v1\nusername=test\npassword=unchanged\n"
    "passive_first=50010\npassive_last=50073\n";
static char disk_config[SETTINGS_CONFIG_MAX + 1],
    disk_temp[SETTINGS_CONFIG_MAX + 1];
static bool temporary_exists, backup_exists;
static unsigned step, fail_step, close_count, publish_count;
static bool short_read, short_write;
static Result failure_result;
static Result operation(void) {
  return ++step == fail_step ? failure_result : RES_OK;
}
Result fStat(const char *path, FILINFO *info) {
  (void)info;
  assert(strstr(path, "settings.bak"));
  return backup_exists ? RES_OK : RES_FR_NO_FILE;
}
Result fOpen(FHandle *handle, const char *path, u8 mode) {
  Result result = operation();
  if (result) {
    return result;
  }
  if (strstr(path, "firmftp.ini")) {
    assert(mode == (FA_READ | FA_OPEN_EXISTING));
    *handle = 1;
  } else {
    assert(strstr(path, "settings.tmp") && mode == (FA_WRITE | FA_CREATE_NEW));
    if (temporary_exists) {
      return RES_FR_EXIST;
    }
    temporary_exists = true;
    *handle = 2;
  }
  return RES_OK;
}
u32 fSize(FHandle handle) {
  assert(handle == 1);
  return strlen(disk_config);
}
Result fRead(FHandle handle, void *data, u32 bytes, u32 *read) {
  assert(handle == 1);
  Result result = operation();
  *read = short_read ? bytes - 1 : bytes;
  memcpy(data, disk_config, *read);
  return result;
}
Result fWrite(FHandle handle, const void *data, u32 bytes, u32 *written) {
  assert(handle == 2);
  Result result = operation();
  *written = short_write ? bytes - 1 : bytes;
  memcpy(disk_temp, data, *written);
  disk_temp[*written] = 0;
  return result;
}
Result fSync(FHandle handle) {
  assert(handle == 2);
  return operation();
}
Result fClose(FHandle handle) {
  assert(handle == 1 || handle == 2);
  ++close_count;
  return operation();
}
Result fUnlink(const char *path) {
  assert(strstr(path, "settings.tmp"));
  temporary_exists = false;
  return 0;
}
Result fReplace(const char *temporary,
                const char *destination,
                const char *backup) {
  assert(strstr(temporary, "settings.tmp") &&
         strstr(destination, "firmftp.ini") && strstr(backup, "settings.bak"));
  ++publish_count;
  Result result = operation();
  if (!result) {
    strcpy(disk_config, disk_temp);
    temporary_exists = false;
  }
  return result;
}
static void reset(void) {
  strcpy(disk_config, initial);
  memset(disk_temp, 0, sizeof(disk_temp));
  temporary_exists = backup_exists = short_read = short_write = false;
  step = fail_step = close_count = publish_count = 0;
  failure_result = RES_FR_DISK_ERR;
}
int main(void) {
  SettingsValues values = {.brightness = 0.4f,
                           .passive_first = 50010,
                           .passive_last = 50073,
                           .display_level = 2,
                           .file_level = 3,
                           .port = 2121,
                           .mdns_hostname = "firmftp",
                           .log_file_max_bytes = 1048576,
                           .log_keep_files = 8,
                           .write_protect = 1,
                           .max_sessions = 4,
                           .scrollback_bytes = 196608};
  SettingsRequest request = {.values = values};
  reset();
  request.values.passive_last = request.values.passive_first - 1;
  assert(settings_save_native(&request) == RES_INVALID_ARG && !step);
  request.values = values;
  assert(!settings_save_native(&request));
  assert(strstr(disk_config, "password=unchanged\n"));
  assert(strstr(disk_config, "brightness=0.400000\n"));
  assert(close_count == 2 && publish_count == 1 && !temporary_exists);
  unsigned operations = step;
  for (unsigned failure = 1; failure <= operations; ++failure) {
    reset();
    fail_step = failure;
    assert(settings_save_native(&request));
    assert(!strcmp(disk_config, initial));
    if (failure < operations) {
      assert(!publish_count);
    }
  }
  reset();
  fail_step = operations;
  failure_result = RES_FR_LOCKED;
  assert(settings_save_native(&request) == RES_FR_LOCKED);
  assert(!temporary_exists && !strcmp(disk_config, initial));
  reset();
  short_read = true;
  assert(settings_save_native(&request) && !publish_count);
  reset();
  short_write = true;
  assert(settings_save_native(&request) && !publish_count && !temporary_exists);
  reset();
  backup_exists = true;
  assert(settings_save_native(&request) == RES_FR_EXIST && !step);
  reset();
  temporary_exists = true;
  strcpy(disk_temp, "owned by someone else");
  assert(settings_save_native(&request) == RES_FR_EXIST &&
         !strcmp(disk_temp, "owned by someone else"));
  reset();
  strcpy(disk_config, "not an INI");
  assert(settings_save_native(&request) && !publish_count);
  reset();
  request.login =
      (SettingsLogin){.fields = SETTINGS_USERNAME, .username = "edited"};
  assert(!settings_save_native(&request));
  assert(strstr(disk_config, "username=edited\n"));
  assert(strstr(disk_config, "password=unchanged\n"));
  reset();
  request.login.fields |= SETTINGS_PASSWORD;
  strcpy(request.login.password, "updated #= password");
  fail_step = 7;  // Sync failure must not publish credentials.
  assert(settings_save_native(&request));
  assert(!strcmp(disk_config, initial) && !publish_count);
  reset();
  assert(!settings_save_native(&request));
  assert(strstr(disk_config, "password=updated #= password\n"));
  reset();
  request.login.password[0] = '\n';
  assert(settings_save_native(&request) == RES_INVALID_ARG && !step);
  puts(
      "Settings storage: short IO, write/sync/close/publication errors, "
      "collision refusal PASS");
}
