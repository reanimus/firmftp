/* SPDX-License-Identifier: GPL-3.0-only */
#include "settings.h"
#include "ftp.h"
#include "ftp_memory.h"
#include "log_native.h"
#include "ipc_arguments.h"
#include "drivers/pxi.h"

static FTP_WORK alignas(32) SettingsRequest request;
static FTP_WORK alignas(32) uint32_t reply[8];
static bool pending, completed;
static uint32_t completion;

bool settings_submit_login_native(const SettingsValues *values,
                                  const SettingsLogin *login) {
  if (pending || completed || !settings_values_valid(values) ||
      !settings_ports_valid(values) ||
      (login && !settings_login_valid(login)) ||
      !log_native_storage_available() || !ftp_native_storage_yield()) {
    return false;
  }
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
  if (!completed || !result) {
    return false;
  }
  *result = completion;
  completed = false;
  return true;
}

bool settings_submit_native(const SettingsValues *values) {
  return settings_submit_login_native(values, NULL);
}
