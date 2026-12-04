/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "event_log.h"
#include "log_display.h"

extern EventLog runtime_log;
void log_native_init(bool (*pump)(void));
/* Optional synchronous presentation hook. It must copy the borrowed text and
 * must not poll storage or reenter the logger. NULL restores the text console.
 * Changing the viewport returns to the live tail; width stays LOG_COLUMNS. */
typedef void (*LogDisplay)(const LogDisplayStatus *status,
                           const char rows[][LOG_COLUMNS + 1],
                           size_t row_count,
                           bool history);
void log_native_display(LogDisplay display, unsigned rows);
void log_native_configure(LogLevel display_level,
                          LogLevel file_level,
                          bool enabled,
                          size_t bytes,
                          size_t file_bytes,
                          unsigned keep_files);
void log_native_tick(uint32_t keys);
void log_native_input(uint32_t held, uint32_t down);
void log_native_resume(void);
void log_native_pause(void);
bool log_native_storage_busy(void);
void log_native_flush(bool finish);
void log_native_poll(
    void); /* Called at the shared storage scheduling boundary. */

// Local settings may share the asynchronous storage phase even while scanning.
// False during private NAND/configuration ownership and shutdown draining.
bool log_native_storage_available(void);
