/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "test_stream.h"
#define TCP_DIAG_PORT 50003u
#define TCP_DIAG_WAIT_MS 120000u
#define TCP_DIAG_IDLE_MS 30000u
#define TCP_DIAG_CLOSE_MS 5000u
#define TCP_DIAG_SESSION_MS 900000u
typedef enum {
  TCP_DIAG_OK,
  TCP_DIAG_INIT,
  TCP_DIAG_CRYPTO,
  TCP_DIAG_CLIENT_TIMEOUT,
  TCP_DIAG_IDLE,
  TCP_DIAG_DEADLINE,
  TCP_DIAG_PROTOCOL,
  TCP_DIAG_CONNECTION,
  TCP_DIAG_EARLY_CLOSE,
  TCP_DIAG_CLOSE_TIMEOUT,
  TCP_DIAG_RESOURCE
} TcpDiagError;

typedef struct {
  TcpDiagError error;
  TestStreamResult stream;
  bool started;
  bool accepted;
  bool peer_fin;
  bool closing;
  bool done;
  bool stopped;
  bool secret_cleared;
  uint32_t received;
  uint32_t consumed;
  uint32_t queued;
  uint32_t acked;
  uint32_t refused;
  uint32_t busy;
  uint32_t elapsed_ms;
  uint16_t pending;
  uint16_t pending_high;
} TcpDiagResult;

// One ARM11 application owner, raw lwIP context. No I/O/heap outside lwIP's
// fixed pools. Retains one RX pbuf until consumed, credits only consumed bytes;
// TX COPY separates queued/ACKed bytes. Tick must run with IP timers/RX.
// start follows DHCP; stop precedes netif teardown and clears secret/workspace.
// No pointers into packet or secret storage escape these calls.
bool net_tcp_seed(const uint8_t pmk[32], const uint8_t snonce[32]);
bool tcp_diag_start(uint32_t now);
void tcp_diag_tick(uint32_t now);
void tcp_diag_stop(void);
const TcpDiagResult *tcp_diag_result(void);
const char *tcp_diag_error_name(TcpDiagError e);
