/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
  NET_TIME_IDLE,
  NET_TIME_RESOLVING,
  NET_TIME_WAITING,
  NET_TIME_RECEIVED,
  NET_TIME_SYNCED,
  NET_TIME_FAILED,
  NET_TIME_CLOCK_FAILED,
  NET_TIME_CANCELLED
} NetTimeState;
// Public time services the operator can choose between. Each is one
// load-balanced name resolved for every request; no address is pinned.
typedef enum {
  NET_TIME_CLOUDFLARE,
  NET_TIME_POOL,
  NET_TIME_SOURCES
} NetTimeSource;
typedef struct {
  NetTimeState state;
  NetTimeSource source;  // Service of the latest request; unset while IDLE.
  int64_t utc;
  const char *message;  // Static, user-facing text; never a borrowed packet.
} NetTimeResult;

// One manual transaction in the lwIP application context. Poll uses the UI's
// monotonic clock, never RTC time. No background synchronization or RTC I/O.
// Any request pauses every service for a minute; a service that declines is
// left alone for an hour while the other stays usable. Both pauses survive
// reconnects. Link loss/shutdown cancels pending results.
bool net_time_start(uint32_t now_ms, NetTimeSource source);
void net_time_poll(uint32_t now_ms);
void net_time_cancel(void);
bool net_time_available(uint32_t now_ms, NetTimeSource source);
// Static display name ("Cloudflare") and queried host name; NULL if invalid.
const char *net_time_source_name(NetTimeSource source);
const char *net_time_source_host(NetTimeSource source);
const NetTimeResult *net_time_result(void);
// Consume success in main, outside lwIP callbacks. Record checked RTC outcome.
bool net_time_take(int64_t *utc);
void net_time_applied(bool success);

// lwIP SNTP hooks. Callback only captures a result; main owns the RTC write.
struct pbuf;
bool net_time_validate(struct pbuf *packet);
void net_time_nonce(int32_t *seconds, uint32_t *fraction);
void net_time_received(uint32_t seconds, uint32_t fraction);
