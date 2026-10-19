#include "ftp_time.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

int main(void) {
  int64_t n, back;
  char text[15];
  assert(ftp_calendar(2000, 2, 29, 23, 59, 58, &n));
  assert(ftp_time_text(n, text) && !strcmp(text, "20000229235958"));
  assert(!ftp_calendar(2100, 2, 29, 0, 0, 0, &back));
  assert(!ftp_calendar(2025, 2, 29, 0, 0, 0, &back));
  assert(!ftp_calendar(2026, 4, 31, 0, 0, 0, &back));
  for (int y = 1981; y <= 2106; ++y) {
    for (int m = 1; m <= 12; ++m) {
      for (int offset = -840; offset <= 840; offset += 15) {
        assert(ftp_calendar(y, m, 1, 0, 0, 0, &n));
        uint32_t p = ftp_utc_fat(n, offset);
        assert(p && ftp_fat_utc(p, offset, &back) && back == n);
      }
    }
  }
  assert(!ftp_fat_utc(0, 0, &n));
  assert(!ftp_fat_utc(0xffffffff, 0, &n));
  uint8_t rtc[] = {0x58, 0x59, 0x23, 0, 0x31, 0x12, 0x26};
  assert(ftp_rtc_utc(rtc, 0, &n) && ftp_time_text(n, text) &&
         !strcmp(text, "20261231235958"));
  assert(ftp_fat_utc(ftp_utc_fat(n, 120), 120, &back) && back == n);
  rtc[0] = 0x6a;
  assert(!ftp_rtc_utc(rtc, 0, &n));
  assert(ftp_time_parse("20240229235959.999", &n));
  assert(ftp_fat_utc(ftp_utc_fat(n, -420), -420, &back) && back == n - 1);
  const char *bad[] = {"",
                       "2024022923595",
                       "20230229235959",
                       "20240230235959",
                       "20240229235960",
                       "20240229235959.",
                       "20240229235959.x",
                       "20240229235959Z"};
  for (unsigned i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
    assert(!ftp_time_parse(bad[i], &n));
  }
  puts("calendar / BCD / FAT UTC conversion PASS");
}
