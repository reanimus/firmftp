/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "update.h"
typedef enum {
  UPDATE_IDLE,
  UPDATE_CHECKING,
  UPDATE_AVAILABLE,
  UPDATE_CURRENT,
  UPDATE_DOWNLOADING,
  UPDATE_WAIT_STORAGE,
  UPDATE_INSTALLING,
  UPDATE_INSTALLED,
  UPDATE_FAILED,
  UPDATE_CANCELLED
} AppUpdateState;
typedef struct {
  AppUpdateState state;
  bool can_check, can_install;
  uint32_t received_bytes, total_bytes;  // Download only, not SD durability.
  char message[160], version[UPDATE_VERSION_MAX], path[UPDATE_PATH_MAX];
} AppUpdateResult;
// Application-context only. Explicit requests; nothing is scheduled at boot or
// after reconnect. A submitted ARM9 installation drains even during shutdown.
void app_update_poll(uint32_t now, bool connected, bool stopping, int64_t utc);
void app_update_check(void);
void app_update_install(void);
void app_update_cancel(void);
const AppUpdateResult *app_update_result(void);
