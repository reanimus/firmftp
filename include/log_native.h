/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "event_log.h"
#include "log_display.h"

extern EventLog runtime_log;
void log_native_init(bool (*pump)(void));
/* Optional synchronous presentation hook. It must copy the borrowed text and
 * must not poll storage or reenter the logger. NULL disables presentation.
 * Changing the viewport returns to the live tail; width stays LOG_COLUMNS. */
typedef void (*LogDisplay)(const LogDisplayStatus *status,
                           const char rows[][LOG_COLUMNS + 1],
                           const LogLevel *levels,
                           size_t row_count,
                           bool history);
void log_native_display(LogDisplay display, unsigned rows);
void log_native_configure(LogLevel display_level,
                          LogLevel file_level,
                          bool enabled,
                          size_t bytes,
                          size_t file_bytes,
                          unsigned keep_files);
// Reserve the replacement ring before submitting a save. Only commit it on
// success.
bool log_native_prepare(size_t bytes, bool enabled);
void log_native_cancel(void);
void log_native_apply(size_t bytes, bool enabled, size_t limit, unsigned keep);
void log_native_tick(uint32_t keys);
void log_native_input(uint32_t held, uint32_t down);
void log_native_resume(void);
void log_native_pause(void);
// Permanently defer new background writes until the final sync and close.
// `reason` is a static literal recorded in the final marker, such as
// "POWER held"; the logger keeps the pointer, not a copy.
void log_native_emergency(const char *reason);
// Terminal media loss. Collect an accepted PXI reply without chaining another
// operation or attempting to sync, close or rotate files on missing media.
void log_native_sd_removed(void);
bool log_native_storage_busy(void);
void log_native_flush(bool finish);
void log_native_poll(
    void); /* Called at the shared storage scheduling boundary. */

// Local settings may share the asynchronous storage phase even while scanning.
// False during private NAND/configuration ownership and shutdown draining.
bool log_native_storage_available(void);
// Screenshots may also use a mounted SD on the configuration error screen.
bool log_native_storage_window(void);
