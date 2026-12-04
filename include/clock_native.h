/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>
#include <stdbool.h>

// ARM11 application context only. No RTC writes; future NTP may set raw RTC
// UTC. Configure once PXI is initialized, before opening any writable files.
void clock_native_configure(int fat_offset);
void clock_native_poll(uint32_t now);

// Cached UTC sample; no I/O, false before a valid RTC sample or after failure.
bool clock_native_utc(int64_t *seconds);

#include "timezone.h"
void clock_native_timezone(const TimeZone *zone);
