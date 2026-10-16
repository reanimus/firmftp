/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Calendar arithmetic is independent of libc timezone and OS RTC adjustments.
 * FAT has two-second resolution and no timezone. Offset is minutes east of UTC. */
bool ftp_calendar(int y,int m,int d,int h,int min,int s,int64_t *seconds);
bool ftp_time_text(int64_t seconds,char out[15]);
bool ftp_fat_utc(uint32_t packed,int offset_minutes,int64_t *seconds);
uint32_t ftp_utc_fat(int64_t seconds,int offset_minutes);
bool ftp_rtc_utc(const uint8_t rtc[7],int32_t correction,int64_t *seconds);

bool ftp_time_parse(const char *text,int64_t *seconds);
