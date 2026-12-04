/* SPDX-License-Identifier: GPL-3.0-only */
#include "timezone.h"
#include "ftp_time.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t bytes[TIMEZONE_FILE_MAX], damaged[TIMEZONE_FILE_MAX];
static size_t load(const char *name, TimeZone *zone) {
  char path[256];
  snprintf(path,
           sizeof(path),
           "build/tzdb/%s/zoneinfo/%s",
           timezone_version(),
           name);
  FILE *file = fopen(path, "rb");
  assert(file);
  size_t length = fread(bytes, 1, sizeof(bytes), file);
  assert(!ferror(file) && feof(file));
  fclose(file);
  if (!timezone_parse(zone, bytes, length)) {
    fprintf(stderr, "Invalid zone: %s\n", name);
  }
  assert(timezone_parse(zone, bytes, length));
  return length;
}
static int64_t date(const char *text) {
  int64_t value;
  assert(ftp_time_parse(text, &value));
  return value;
}
int main(int argc, char **argv) {
  TimeZone zone;
  if (argc == 2 && !strcmp(argv[1], "--samples")) {
    const char *dates[] = {"19800101000000",
                           "20000701000000",
                           "20260101000000",
                           "20380701000000",
                           "20500101000000",
                           "21070701000000"};
    for (size_t i = 0; i < timezone_count(); ++i) {
      load(timezone_name(i), &zone);
      for (unsigned j = 0; j < 6; ++j) {
        int32_t offset;
        int64_t utc = date(dates[j]);
        if (timezone_offset(&zone, utc, &offset)) {
          printf(
              "%s %lld %ld\n", timezone_name(i), (long long)utc, (long)offset);
        }
      }
    }
    return 0;
  }
  assert(timezone_name_valid("") && timezone_name_valid("America/Los_Angeles"));
  assert(!timezone_name_valid("../America/Los_Angeles") &&
         !timezone_name_valid("invalid/zone"));
  assert(!timezone_name(timezone_count()));
  for (size_t i = 0; i < timezone_count(); ++i) {
    load(timezone_name(i), &zone);
  }
  size_t length = load("America/Los_Angeles", &zone);
  int32_t offset;
  assert(timezone_offset(&zone, date("20250101000000"), &offset) &&
         offset == -28800);
  assert(timezone_offset(&zone, date("21070701000000"), &offset) &&
         offset == -25200);
  int64_t utc;
  assert(timezone_local_utc(&zone, date("20251102013000"), &utc) &&
         utc == date("20251102083000"));
  assert(!timezone_local_utc(&zone, date("20250309023000"), &utc));
  assert(!timezone_offset(&zone, -1, &offset) &&
         !timezone_offset(&zone, TIMEZONE_END, &offset));
  uint32_t fat = ftp_zone_utc_fat(date("20250701120000"), 0, &zone);
  assert(ftp_zone_fat_utc(fat, 0, &zone, &utc) &&
         utc == date("20250701120000"));
  for (size_t n = 0; n < length; ++n) {
    assert(!timezone_parse(&zone, bytes, n));
  }
  uint32_t random = 17;
  for (unsigned i = 0; i < 20000; ++i) {
    memcpy(damaged, bytes, length);
    random = random * 1664525u + 1013904223u;
    damaged[random % length] ^= (uint8_t)(random >> 24) | 1;
    if (timezone_parse(&zone, damaged, length)) {
      (void)timezone_offset(&zone, random, &offset);
      (void)timezone_local_utc(&zone, random, &utc);
    }
  }
  puts(
      "Timezone: all packaged zones, future DST, folds/gaps, bounds and 20000 "
      "mutations PASS");
}
