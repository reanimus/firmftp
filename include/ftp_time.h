/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Calendar arithmetic is independent of libc timezone and OS RTC adjustments.
// FAT has two-second resolution and no timezone. Offset is minutes east of UTC.
bool ftp_calendar(int y, int m, int d, int h, int min, int s, int64_t *out);
bool ftp_time_text(int64_t n, char out[15]);
bool ftp_fat_utc(uint32_t p, int offset, int64_t *n);
uint32_t ftp_utc_fat(int64_t n, int offset);
bool ftp_rtc_utc(const uint8_t r[7], int32_t correction, int64_t *n);

bool ftp_time_parse(const char *p, int64_t *n);

#include "timezone.h"
bool ftp_zone_fat_utc(uint32_t fat,
                      int fallback,
                      const TimeZone *zone,
                      int64_t *utc);
uint32_t ftp_zone_utc_fat(int64_t utc, int fallback, const TimeZone *zone);
bool ftp_zone_local(int64_t utc,
                    int fallback,
                    const TimeZone *zone,
                    int64_t *local);
