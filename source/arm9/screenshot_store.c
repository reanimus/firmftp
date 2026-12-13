/* SPDX-License-Identifier: GPL-3.0-only */
#include "screenshot.h"
#include "fs.h"
#include <stdio.h>
#include <string.h>

#define DIRECTORY "sdmc:/3ds/firmftp/screenshots"

static Result ensure_directory(const char *path) {
  FILINFO info;
  Result result = fStat(path, &info);
  if (result == RES_FR_NO_FILE || result == RES_FR_NO_PATH) {
    return fMkdir(path);
  }
  if (!result && !(info.fattrib & AM_DIR)) {
    return RES_FR_DENIED;
  }
  return result;
}

uint32_t screenshot_save_native(const uint8_t *png, uint32_t size) {
  if (!png || size < 8 || size > SCREENSHOT_MAX_BYTES ||
      memcmp(png, "\x89PNG\r\n\x1a\n", 8)) {
    return RES_INVALID_ARG;
  }
  const char *parents[] = {"sdmc:/3ds", "sdmc:/3ds/firmftp", DIRECTORY};
  for (unsigned i = 0; i < 3; ++i) {
    Result result = ensure_directory(parents[i]);
    if (result) {
      return result;
    }
  }

  // The shared FAT clock already accounts for the configured time zone.
  // Its two-second resolution makes collisions normal even with a valid RTC.
  unsigned time = get_fattime();
  char prefix[24] = "screenshot";
  if (time) {
    snprintf(prefix,
             sizeof(prefix),
             "%04u%02u%02u-%02u%02u%02u",
             1980 + (time >> 25),
             (time >> 21) & 15,
             (time >> 16) & 31,
             (time >> 11) & 31,
             (time >> 5) & 63,
             (time & 31) * 2);
  }

  static unsigned next_number;
  for (unsigned attempt = 0; attempt < 1000; ++attempt) {
    char destination[80], temporary[80];
    unsigned number = next_number++ % 1000;
    snprintf(destination,
             sizeof(destination),
             DIRECTORY "/%s-%03u.png",
             prefix,
             number);
    snprintf(
        temporary, sizeof(temporary), DIRECTORY "/%s-%03u.tmp", prefix, number);
    FILINFO info;
    Result result = fStat(destination, &info);
    if (!result) {
      continue;
    }
    if (result != RES_FR_NO_FILE) {
      return result;
    }

    // All SD operations are serialized for this transaction. Never adopt
    // another file or replace a previous capture, even after a clock reset.
    FHandle handle;
    result = fOpen(&handle, temporary, FA_CREATE_NEW | FA_WRITE);
    if (result == RES_FR_EXIST) {
      continue;
    }
    if (result) {
      return result;
    }
    uint32_t written = 0;
    result = fWrite(handle, png, size, &written);
    if (!result && written != size) {
      result = RES_FR_DISK_ERR;
    }
    if (!result) {
      result = fSync(handle);
    }
    Result closed = fClose(handle);
    if (closed) {
      return result ? result : closed;
    }
    if (!result) {
      result = fRename(temporary, destination);
      if (result != RES_FR_EXIST && result != RES_FR_LOCKED) {
        // Retain the staging file on ambiguous media/rename failures.
        return result;
      }
    }
    (void)fUnlink(temporary);
    return result;
  }
  return RES_FR_EXIST;
}
