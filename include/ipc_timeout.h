/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "ipc_handler.h"
#include "settings.h"
#include "screenshot.h"
#include "update_native.h"
#include "storage_timeout.h"

// Match complete commands, including their descriptor layout. FOPEN can
// truncate an existing file; direct upload OPEN can truncate or seek. Neither
// operation's work is bounded by the network transfer-buffer size.
static inline uint32_t firmftp_ipc_timeout_ms(uint32_t command) {
  switch (command) {
    case IPC_CMD9_FGETFREE:
    case IPC_CMD9_FOPEN:
    case IPC_CMD9_FLSEEK:
    case IPC_CMD9_FUNLINK:
    case IPC_CMD9_FREMOVE:
    case IPC_CMD9_SCREENSHOT_SAVE:
    case IPC_CMD9_SETTINGS_SAVE:
    case IPC_CMD9_UPDATE_FALLBACK:
    case IPC_CMD9_UPDATE_INSTALL:
    case IPC_CMD9_FREPLACE:
    case IPC_CMD9_FUPLOAD_OPEN:
    case IPC_CMD9_FTRUNCATE:
      return STORAGE_CHAIN_TIMEOUT_MS;
    default:
      return STORAGE_SHORT_TIMEOUT_MS;
  }
}
