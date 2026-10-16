/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "event_log.h"
extern EventLog runtime_log;
void log_native_init(bool (*pump)(void));
void log_native_configure(LogLevel display,LogLevel file,bool,size_t,size_t,unsigned);
void log_native_tick(uint32_t keys_down);
void log_native_input(uint32_t keys_held,uint32_t keys_down);
void log_native_resume(void);
void log_native_pause(void);
void log_native_flush(bool finish);
void log_native_poll(void); /* Called at the shared storage scheduling boundary. */
