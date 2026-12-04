/* SPDX-License-Identifier: GPL-3.0-only */
#include "ftp_time.h"
#include <stdio.h>
#include <string.h>

static bool leap(int y) {
  return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
}

static int days(int y, int m) {
  static const int n[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return n[m - 1] + (m == 2 && leap(y));
}

bool ftp_calendar(int y, int m, int d, int h, int min, int s, int64_t *out) {
  if (y < 1970 || y > 2107 || m < 1 || m > 12 || d < 1 || d > days(y, m) ||
      h < 0 || h > 23 || min < 0 || min > 59 || s < 0 || s > 59) {
    return false;
  }
  int64_t n = 0;
  for (int a = 1970; a < y; ++a) {
    n += 365 + leap(a);
  }
  for (int a = 1; a < m; ++a) {
    n += days(y, a);
  }
  *out = ((n + d - 1) * 24 + h) * 3600 + min * 60 + s;
  return true;
}

static bool split(int64_t n, int *y, int *m, int *d, int *h, int *min, int *s) {
  int64_t max;
  if (!ftp_calendar(2107, 12, 31, 23, 59, 59, &max) || n < 0 || n > max) {
    return false;
  }
  *s = (int)(n % 60);
  n /= 60;
  *min = (int)(n % 60);
  n /= 60;
  *h = (int)(n % 24);
  n /= 24;
  *y = 1970;
  while (n >= 365 + leap(*y)) {
    n -= 365 + leap(*y);
    ++*y;
  }
  *m = 1;
  while (n >= days(*y, *m)) {
    n -= days(*y, *m);
    ++*m;
  }
  *d = (int)n + 1;
  return true;
}

bool ftp_time_text(int64_t n, char out[15]) {
  int y;
  int m;
  int d;
  int h;
  int min;
  int s;
  if (!split(n, &y, &m, &d, &h, &min, &s)) {
    return false;
  }
  return snprintf(out, 15, "%04d%02d%02d%02d%02d%02d", y, m, d, h, min, s) ==
         14;
}

bool ftp_fat_utc(uint32_t p, int offset, int64_t *n) {
  if (offset < -840 || offset > 840 ||
      !ftp_calendar(1980 + (int)(p >> 25),
                    (p >> 21) & 15,
                    (p >> 16) & 31,
                    (p >> 11) & 31,
                    (p >> 5) & 63,
                    (p & 31) * 2,
                    n)) {
    return false;
  }
  *n -= (int64_t)offset * 60;
  char text[15];
  return ftp_time_text(*n, text);
}

uint32_t ftp_utc_fat(int64_t n, int offset) {
  int y;
  int m;
  int d;
  int h;
  int min;
  int s;
  if (offset < -840 || offset > 840 ||
      !split(n + (int64_t)offset * 60, &y, &m, &d, &h, &min, &s) || y < 1980) {
    return 0;
  }
  return (uint32_t)(y - 1980) << 25 | (uint32_t)m << 21 | (uint32_t)d << 16 |
         (uint32_t)h << 11 | (uint32_t)min << 5 | (uint32_t)s / 2;
}

static int bcd(uint8_t v) {
  return (v & 15) > 9 || (v >> 4) > 9 ? -1 : (v >> 4) * 10 + (v & 15);
}

bool ftp_rtc_utc(const uint8_t r[7], int32_t correction, int64_t *n) {
  int year = bcd(r[6]);
  if (year < 0 || !ftp_calendar(2000 + year,
                                bcd(r[5]),
                                bcd(r[4]),
                                bcd(r[2]),
                                bcd(r[1]),
                                bcd(r[0]),
                                n)) {
    return false;
  }
  *n += correction;
  char text[15];
  return ftp_time_text(*n, text);
}

bool ftp_time_parse(const char *p, int64_t *n) {
  size_t length = strlen(p);
  if (length < 14) {
    return false;
  }
  int fields[6] = {0}, width[] = {4, 2, 2, 2, 2, 2};
  size_t pos = 0;
  for (unsigned i = 0; i < 6; ++i) {
    for (int j = 0; j < width[i]; ++j) {
      char c = p[pos++];
      if (c < '0' || c > '9') {
        return false;
      }
      fields[i] = fields[i] * 10 + c - '0';
    }
  }
  if (length > 14) {
    if (p[14] != '.' || length == 15) {
      return false;
    }
    for (pos = 15; pos < length; ++pos) {
      if (p[pos] < '0' || p[pos] > '9') {
        return false;
      }
    }
  }
  return ftp_calendar(
      fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], n);
}

bool ftp_zone_local(int64_t utc,
                    int fallback,
                    const TimeZone *zone,
                    int64_t *local) {
  char valid[15];
  int32_t offset = 0;
  if (!local || fallback < -840 || fallback > 840 ||
      !ftp_time_text(utc, valid) ||
      (zone && !timezone_offset(zone, utc, &offset))) {
    return false;
  }
  if (!zone) {
    offset = fallback * 60;
  }
  *local = utc + offset;
  return true;
}
bool ftp_zone_fat_utc(uint32_t fat,
                      int fallback,
                      const TimeZone *zone,
                      int64_t *utc) {
  if (!zone) {
    return ftp_fat_utc(fat, fallback, utc);
  }
  int64_t local;
  return ftp_fat_utc(fat, 0, &local) && timezone_local_utc(zone, local, utc);
}
uint32_t ftp_zone_utc_fat(int64_t utc, int fallback, const TimeZone *zone) {
  int64_t local;
  return ftp_zone_local(utc, fallback, zone, &local) ? ftp_utc_fat(local, 0)
                                                     : 0;
}
