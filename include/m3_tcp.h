/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "m3_stream.h"
#define M3_TCP_PORT 50003u
#define M3_TCP_WAIT_MS 120000u
#define M3_TCP_IDLE_MS 30000u
#define M3_TCP_CLOSE_MS 5000u
#define M3_TCP_SESSION_MS 900000u
typedef enum { M3_TCP_OK, M3_TCP_INIT, M3_TCP_CRYPTO, M3_TCP_CLIENT_TIMEOUT,
    M3_TCP_IDLE, M3_TCP_DEADLINE, M3_TCP_PROTOCOL, M3_TCP_CONNECTION,
    M3_TCP_EARLY_CLOSE, M3_TCP_CLOSE_TIMEOUT, M3_TCP_RESOURCE } M3TcpError;
typedef struct {
    M3TcpError error;
    M3StreamResult stream;
    bool started,accepted,peer_fin,closing,done,stopped,secret_cleared;
    uint32_t received,consumed,queued,acked,refused,busy,elapsed_ms;
    uint16_t pending,pending_high;
} M3TcpResult;
/* One ARM11 application owner, raw lwIP context. No I/O/heap outside lwIP's
 * fixed pools. Retains one RX pbuf until consumed, credits only consumed bytes;
 * TX COPY separates queued/ACKed bytes. Tick must run with IP timers/RX.
 * start follows DHCP; stop precedes netif teardown and clears secret/workspace.
 * No pointers into packet or secret storage escape these calls. */
bool m3_tcp_seed(const uint8_t pmk[32],const uint8_t snonce[32]);
bool m3_tcp_start(uint32_t now_ms);
void m3_tcp_tick(uint32_t now_ms);
void m3_tcp_stop(void);
const M3TcpResult *m3_tcp_result(void);
const char *m3_tcp_error_name(M3TcpError);
