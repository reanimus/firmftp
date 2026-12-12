/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>
#include <stdbool.h>

// ARM11 application context only. Configure once PXI is initialized, before
// opening writable files. Raw RTC is UTC; OS-owned time offsets are untouched.
void clock_native_configure(int fat_offset);
void clock_native_poll(uint32_t now);

// Cached UTC sample; no I/O, false before a valid RTC sample or after failure.
bool clock_native_utc(int64_t *seconds);

#include "timezone.h"
void clock_native_apply_timezone(const TimeZone *zone, int minutes);
void clock_native_timezone(const TimeZone *zone);

// Set 2000..2099 UTC and verify readback before publishing cached/FAT time.
// Does not change any monotonic timer. A failed/ambiguous write returns false
// and refreshes or invalidates the cached time from the actual hardware read.
bool clock_native_set_utc(int64_t seconds, uint32_t now_ms);
