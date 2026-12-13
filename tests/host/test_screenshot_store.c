/* SPDX-License-Identifier: GPL-3.0-only */
#include "screenshot.h"
#include "fs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t image[] = "\x89PNG\r\n\x1a\n";
static unsigned clock_word, directories, collisions, leftovers;
static bool short_write, sync_error, close_error, publish_locked;
static unsigned created, synced, closed, removed, published;
static char staged[80], final_name[80];

u32 get_fattime(void) {
  return clock_word;
}

Result fStat(const char *path, FILINFO *info) {
  assert(!strncmp(path, "sdmc:/3ds", 9));
  if (strstr(path, ".png")) {
    if (collisions) {
      --collisions;
      return RES_OK;
    }
    return RES_FR_NO_FILE;
  }
  info->fattrib = AM_DIR;
  return directories < 3 ? RES_FR_NO_FILE : RES_OK;
}
Result fMkdir(const char *path) {
  const char *expected[] = {
      "sdmc:/3ds", "sdmc:/3ds/firmftp", "sdmc:/3ds/firmftp/screenshots"};
  assert(directories < 3 && !strcmp(path, expected[directories]));
  ++directories;
  return RES_OK;
}
Result fOpen(FHandle *handle, const char *path, u8 mode) {
  assert(mode == (FA_WRITE | FA_CREATE_NEW) && strstr(path, ".tmp"));
  if (leftovers) {
    --leftovers;
    return RES_FR_EXIST;
  }
  ++created;
  strcpy(staged, path);
  *handle = 1;
  return RES_OK;
}
Result fWrite(FHandle handle, const void *data, u32 size, u32 *written) {
  assert(handle == 1 && data == image && size == sizeof(image));
  *written = short_write ? size - 1 : size;
  return RES_OK;
}
Result fSync(FHandle handle) {
  assert(handle == 1);
  ++synced;
  return sync_error ? RES_FR_DISK_ERR : RES_OK;
}
Result fClose(FHandle handle) {
  assert(handle == 1);
  ++closed;
  return close_error ? RES_FR_DISK_ERR : RES_OK;
}
Result fUnlink(const char *path) {
  assert(!strcmp(path, staged));
  ++removed;
  return RES_OK;
}
Result fRename(const char *source, const char *destination) {
  assert(!strcmp(source, staged) && strstr(destination, ".png"));
  assert(closed == created && !short_write && !sync_error && !close_error);
  if (publish_locked) {
    return RES_FR_LOCKED;
  }
  ++published;
  strcpy(final_name, destination);
  return RES_OK;
}

int main(void) {
  assert(screenshot_save_native(image, 7) == RES_INVALID_ARG && !created);
  clock_word =
      (46u << 25) | (12u << 21) | (13u << 16) | (9u << 11) | (24u << 5) | 18u;
  collisions = leftovers = 1;
  assert(!screenshot_save_native(image, sizeof(image)));
  assert(directories == 3 && synced == 1 && published == 1 && !removed);
  assert(!strcmp(final_name,
                 "sdmc:/3ds/firmftp/screenshots/20261213-092436-002.png"));
  clock_word = 0;
  assert(!screenshot_save_native(image, sizeof(image)));
  assert(strstr(final_name, "/screenshot-003.png"));
  short_write = true;
  assert(screenshot_save_native(image, sizeof(image)) && synced == 2 &&
         removed == 1);
  short_write = false;
  sync_error = true;
  assert(screenshot_save_native(image, sizeof(image)) && removed == 2);
  sync_error = false;
  close_error = true;
  assert(screenshot_save_native(image, sizeof(image)) && removed == 2);
  close_error = false;
  publish_locked = true;
  assert(screenshot_save_native(image, sizeof(image)) == RES_FR_LOCKED &&
         removed == 3);
  collisions = 1000;
  assert(screenshot_save_native(image, sizeof(image)) == RES_FR_EXIST);
  assert(created == 6 && closed == 6 && published == 2);
  puts(
      "Screenshot storage: naming, collisions, short write, sync, close and "
      "lock checks passed");
}
