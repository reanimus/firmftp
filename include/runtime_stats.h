/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#ifdef FIRMFTP_RUNTIME_STATS
#include "event_log.h"
#include "net_ip.h"

// Application-core only. No allocation, logging or I/O on the measurement
// paths.
void runtime_stack_init(void);
void runtime_allocated(size_t bytes);
void runtime_freed(size_t bytes);
void runtime_loop(uint32_t tick);
void runtime_render(uint32_t ticks);
void runtime_storage(uint32_t command, uint32_t ticks);
void runtime_report(EventLog *log, const NetIpResult *ip);
#endif
