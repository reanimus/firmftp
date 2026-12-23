/* SPDX-License-Identifier: GPL-3.0-only */
#include "net_https.h"
#include "release_version.h"
#include <stdint.h>
#include <time.h>

// Days from 1970-01-01 to a proleptic Gregorian date (Howard Hinnant's
// days_from_civil), valid for every year this project can represent.
static int64_t civil_days(int64_t year, unsigned month, unsigned day) {
  year -= month <= 2;
  int64_t era = (year >= 0 ? year : year - 399) / 400;
  unsigned year_of_era = (unsigned)(year - era * 400);
  unsigned day_of_year =
      (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
  unsigned day_of_era =
      year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
  return era * 146097 + (int64_t)day_of_era - 719468;
}

_Static_assert(sizeof(FIRMFTP_RELEASE_DATE) == sizeof("YYYY-MM-DD"),
               "FIRMFTP_RELEASE_DATE must be YYYY-MM-DD");

int64_t update_clock_floor(void) {
  // Build tooling validates the header. A malformed date still fails closed
  // here: no clock can satisfy the returned floor.
  static const char date[] = FIRMFTP_RELEASE_DATE;
  unsigned field[3] = {0};
  if (date[4] != '-' || date[7] != '-') {
    return INT64_MAX;
  }
  for (unsigned i = 0; i < 10; ++i) {
    if (i == 4 || i == 7) {
      continue;
    }
    if (date[i] < '0' || date[i] > '9') {
      return INT64_MAX;
    }
    unsigned index = i < 4 ? 0 : i < 7 ? 1 : 2;
    field[index] = field[index] * 10 + (unsigned)(date[i] - '0');
  }
  if (field[1] < 1 || field[1] > 12 || field[2] < 1 || field[2] > 31) {
    return INT64_MAX;
  }
  // One day of margin covers a console whose RTC holds local time and a
  // release cut early on its recorded date.
  return (civil_days(field[0], field[1], field[2]) - 1) * 86400;
}
// Application-context TLS wall clock. Certificate checks never read hardware
// or use this value as a network deadline. Zero rejects dated certificates.
static int64_t tls_utc;
void update_tls_set_time(int64_t utc) {
  tls_utc = utc;
}
time_t update_tls_time(time_t *output) {
  if (output) {
    *output = tls_utc;
  }
  return tls_utc;
}

static uint32_t previous_ms;
static uint64_t elapsed_ms;
void update_tls_set_milliseconds(uint32_t now) {
  elapsed_ms += (uint32_t)(now - previous_ms);
  previous_ms = now;
}
int64_t mbedtls_ms_time(void) {
  return elapsed_ms;
}
