/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "event_log.h"

extern EventLog runtime_log;
void log_native_init(bool (*pump)(void));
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
