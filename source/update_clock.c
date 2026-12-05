/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdint.h>
#include <time.h>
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
