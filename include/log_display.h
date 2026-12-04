/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "event_log.h"

typedef enum {
  LOG_DISPLAY_FILE_DISABLED,
  LOG_DISPLAY_FILE_ENABLED,
  LOG_DISPLAY_FILE_CLOSED,
  LOG_DISPLAY_FILE_ERROR
} LogDisplayFileState;

/* Borrowed synchronous snapshot: presentation never accesses the file owner.
 * Levels are configured thresholds, not the severity of the latest entry. */
typedef struct {
  LogLevel display_level;
  LogLevel file_level;
  LogDisplayFileState file_state;
} LogDisplayStatus;
