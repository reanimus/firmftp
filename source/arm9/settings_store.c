/* SPDX-License-Identifier: GPL-3.0-only */
#include "settings.h"
#include "fs.h"
#include <string.h>

// One serialized ARM9 request owns these buffers. Never expose them through
// diagnostics: the untouched INI contains credentials.
static uint8_t original[SETTINGS_CONFIG_MAX], updated[SETTINGS_CONFIG_MAX];
static const char config_path[] = "sdmc:/3ds/firmftp/firmftp.ini";
static const char temporary_path[] = "sdmc:/3ds/firmftp/settings.tmp";
static const char backup_path[] = "sdmc:/3ds/firmftp/settings.bak";

static void erase(void *buffer, size_t size) {
  volatile uint8_t *bytes = buffer;
  while (size--) {
    *bytes++ = 0;
  }
}

static Result ensure_directory(const char *path) {
  Result result = fMkdir(path);
  if (result == RES_FR_EXIST) {
    FILINFO info;
    result = fStat(path, &info);
    if (!result && !(info.fattrib & AM_DIR)) {
      result = RES_FR_DENIED;
    }
  }
  return result;
}

uint32_t settings_save_native(const SettingsRequest *request) {
  if (!request || !settings_values_valid(&request->values) ||
      !settings_ports_valid(&request->values) ||
      !settings_login_valid(&request->login)) {
    return RES_INVALID_ARG;
  }
  FILINFO info;
  Result result = fStat(backup_path, &info);
  if (result != RES_FR_NO_FILE && result != RES_FR_NO_PATH) {
    return result ? result : RES_FR_EXIST;
  }
  FHandle handle;
  result = fOpen(&handle, config_path, FA_READ | FA_OPEN_EXISTING);
  bool creating = result == RES_FR_NO_FILE || result == RES_FR_NO_PATH;
  uint32_t size = 0, received = 0;
  Result closed = RES_OK;
  if (creating) {
    size = settings_default_config(original, sizeof(original));
    result = size ? ensure_directory("sdmc:/3ds") : RES_INVALID_ARG;
    if (!result) {
      result = ensure_directory("sdmc:/3ds/firmftp");
    }
  } else if (!result) {
    size = fSize(handle);
    if (!size || size > sizeof(original)) {
      result = RES_INVALID_ARG;
    } else {
      result = fRead(handle, original, size, &received);
      if (!result && received != size) {
        result = RES_FR_DISK_ERR;
      }
    }
    closed = fClose(handle);
    if (!result) {
      result = closed;
    }
  }
  size_t bytes = 0;
  if (!result && !settings_rewrite_login(original,
                                         size,
                                         &request->values,
                                         &request->login,
                                         updated,
                                         sizeof(updated),
                                         &bytes)) {
    result = RES_INVALID_ARG;
  }
  // Exclusive creation: never adopt or remove an unknown leftover. The old
  // INI remains intact until the staged file has been written/synced/closed.
  if (!result) {
    result = fOpen(&handle, temporary_path, FA_WRITE | FA_CREATE_NEW);
    if (!result) {
      uint32_t written = 0;
      result = fWrite(handle, updated, bytes, &written);
      if (!result && written != bytes) {
        result = RES_FR_DISK_ERR;
      }
      if (!result) {
        result = fSync(handle);
      }
      closed = fClose(handle);
      if (!result) {
        result = closed;
      }
      if (!result) {
        // Shared publication checks honor FTP file/ancestor locks. On an
        // ambiguous failure retain the temporary/backup for manual recovery.
        result = creating ? fRename(temporary_path, config_path)
                          : fReplace(temporary_path, config_path, backup_path);
        if (result == RES_FR_LOCKED) {
          // A pre-existing reader/writer prevents the first rename. No other
          // command can create a lock during this serialized transaction.
          (void)fUnlink(temporary_path);
        }
      } else if (!closed) {
        (void)fUnlink(temporary_path);
      }
    }
  }
  erase(original, sizeof(original));
  erase(updated, sizeof(updated));
  return result;
}
