/* SPDX-License-Identifier: GPL-3.0-only */
#include "settings.h"
#include "update_native.h"
#include <string.h>
#include "ftp.h"
#include "ftp_memory.h"
#include "log_native.h"
#include "ipc_arguments.h"
#include "drivers/pxi.h"

static FTP_WORK alignas(32) SettingsRequest request;
static FTP_WORK alignas(32) uint32_t reply[8];
static bool pending, completed, update_operation;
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
  update_operation = false;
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
    pending = false;
    completed = true;
  }
}
bool settings_busy_native(void) {
  return pending;
}
bool settings_result_native(uint32_t *result) {
  if (!completed || !result || update_operation) {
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
  update_operation = true;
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
  update_operation = true;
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
  return update_operation && pending;
}
bool update_result_native(uint32_t *result) {
  if (!completed || !update_operation || !result) {
    return false;
  }
  *result = completion;
  completed = false;
  return true;
}
