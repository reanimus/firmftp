/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef enum {
  HTTPS_IDLE,
  HTTPS_RUNNING,
  HTTPS_DONE,
  HTTPS_FAILED
} HttpsState;
// A single application-context HTTPS GET. The caller's output buffer remains
// borrowed until cancel or a terminal state. No filesystem
// operations/callbacks. Only the fixed GitHub release hosts are accepted,
// including redirects.
bool net_https_start(
    const char *url, void *output, size_t capacity, uint32_t now, int64_t utc);
void net_https_poll(uint32_t now, int64_t utc);
void net_https_cancel(void);
HttpsState net_https_state(void);
size_t net_https_size(void);
// Body bytes received so far; excludes headers and redirect responses.
size_t net_https_received(void);
const char *net_https_error(void);
// Protocol version and cipher suite of the most recent verified connection,
// such as "TLSv1.3 TLS1-3-CHACHA20-POLY1305-SHA256". Each new connection,
// redirects included, clears it until that server's certificate has been
// verified. Public parameters only: no host, key or certificate data.
const char *net_https_negotiated(void);
// Earliest UTC clock accepted for certificate checks: one day before this
// build's FIRMFTP_RELEASE_DATE. A clock older than the running software is
// wrong, and accepting it would let certificates that expired or were revoked
// since then validate. Each release therefore narrows that window.
int64_t update_clock_floor(void);
// X.509 time hook: transaction-owned UTC, never a hardware operation.
#include <time.h>
time_t update_tls_time(time_t *output);
void update_tls_set_time(int64_t utc);
void update_tls_set_milliseconds(uint32_t now);
