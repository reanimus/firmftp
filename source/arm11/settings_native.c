/* SPDX-License-Identifier: GPL-3.0-only */
#include "settings.h"
#include "screenshot.h"
#include "update_native.h"
#include <string.h>
#include <stdlib.h>
#include "ftp.h"
#include "ftp_memory.h"
#include "log_native.h"
#include "ipc_arguments.h"
#include "drivers/pxi.h"

static FTP_WORK alignas(32) SettingsRequest request;
static FTP_WORK alignas(32) uint32_t reply[8];
static bool pending, completed;
static enum {
  SAVE_SETTINGS,
  UPDATE,
  SCREENSHOT
} operation;
static uint8_t *screenshot;
static size_t screenshot_size;
static FTP_WORK alignas(32) struct {
  UpdateManifest value;
  uint8_t padding[28];
} update_manifest;
static_assert(sizeof(update_manifest) % 32 == 0,
              "Update manifest owns whole cache lines");
static FTP_WORK alignas(32) char update_path[UPDATE_PATH_MAX];
static uint32_t completion;

bool settings_submit_login_native(const SettingsValues *values,
                                  const SettingsLogin *login) {
  if (pending || completed || !settings_values_valid(values) ||
      !settings_ports_valid(values) ||
      (login && !settings_login_valid(login)) ||
      !log_native_storage_available() || !ftp_native_storage_yield()) {
    return false;
  }
  operation = SAVE_SETTINGS;
  settings_erase(&request, sizeof(request));
  request.values = *values;
  if (login) {
    request.login = *login;
  }
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_SETTINGS_SAVE)] = {0};
  ipc_set_buffer(arguments, 0, &request, sizeof(request));
  ipc_set_buffer(arguments, 1, reply, sizeof(reply));
  pending = PXI_beginCmd(IPC_CMD9_SETTINGS_SAVE,
                         arguments,
                         FIRMFTP_IPC_WORDS(IPC_CMD9_SETTINGS_SAVE));
  if (!pending) {
    settings_erase(&request, sizeof(request));
  }
  return pending;
}
void settings_poll_native(void) {
  // PXI enforces an independent timer deadline and retains buffers on faults.
  if (pending && PXI_pollCmd(&completion)) {
    settings_erase(&request, sizeof(request));
    if (operation == SCREENSHOT) {
      settings_erase(screenshot, screenshot_size);
      free(screenshot);
      screenshot = NULL;
    }
    pending = false;
    completed = true;
  }
}
bool settings_busy_native(void) {
  return pending;
}
bool settings_result_native(uint32_t *result) {
  if (!completed || !result || operation != SAVE_SETTINGS) {
    return false;
  }
  *result = completion;
  completed = false;
  return true;
}

bool settings_submit_native(const SettingsValues *values) {
  return settings_submit_login_native(values, NULL);
}

// These requests use the same application-context owner as settings saves.
// Log/FTP arbitration therefore needs no second independent PXI poller.
bool update_path_submit_native(void) {
  if (pending || completed || !log_native_storage_available() ||
      !ftp_native_storage_yield()) {
    return false;
  }
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_UPDATE_PATH)] = {0};
  ipc_set_buffer(arguments, 0, update_path, sizeof(update_path));
  operation = UPDATE;
  pending = PXI_beginCmd(
      IPC_CMD9_UPDATE_PATH, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_UPDATE_PATH));
  return pending;
}
const char *update_path_native(void) {
  return update_path;
}
bool update_submit_native(const void *image,
                          size_t size,
                          const UpdateManifest *manifest,
                          bool fallback) {
  if (pending || completed || !image || !manifest || size != manifest->size ||
      size < 512 || size > UPDATE_IMAGE_MAX || ((uintptr_t)image & 31) ||
      (size & 511) || !log_native_storage_available() ||
      !ftp_native_storage_yield()) {
    return false;
  }
  update_manifest.value = *manifest;
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_UPDATE_INSTALL)] = {0};
  ipc_set_buffer(
      arguments, 0, &update_manifest.value, sizeof(update_manifest.value));
  ipc_set_buffer(arguments, 1, image, size);
  ipc_set_buffer(arguments, 2, reply, sizeof(reply));
  operation = UPDATE;
  pending = PXI_beginCmd(
      fallback ? IPC_CMD9_UPDATE_FALLBACK : IPC_CMD9_UPDATE_INSTALL,
      arguments,
      FIRMFTP_IPC_WORDS(IPC_CMD9_UPDATE_INSTALL));
  return pending;
}
void update_poll_native(void) {
  settings_poll_native();
}
bool update_busy_native(void) {
  return operation == UPDATE && pending;
}
bool update_result_native(uint32_t *result) {
  if (!completed || operation != UPDATE || !result) {
    return false;
  }
  *result = completion;
  completed = false;
  return true;
}

bool screenshot_submit_native(uint8_t *png, size_t size) {
  if (pending || completed || !png || ((uintptr_t)png & 31) || size < 8 ||
      size > SCREENSHOT_MAX_BYTES || !log_native_storage_window() ||
      !ftp_native_storage_yield()) {
    return false;
  }
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_SCREENSHOT_SAVE)] = {0};
  ipc_set_buffer(arguments, 0, png, size);
  if (!PXI_beginCmd(IPC_CMD9_SCREENSHOT_SAVE,
                    arguments,
                    FIRMFTP_IPC_WORDS(IPC_CMD9_SCREENSHOT_SAVE))) {
    return false;
  }
  // log_native_pause also drains this owner during recovery and shutdown.
  screenshot = png;
  screenshot_size = size;
  operation = SCREENSHOT;
  pending = true;
  return true;
}

bool screenshot_result_native(uint32_t *result) {
  if (!completed || operation != SCREENSHOT || !result) {
    return false;
  }
  *result = completion;
  completed = false;
  return true;
}
