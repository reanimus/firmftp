/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define M3_IP_MTU 1500u
#define M3_ETH_MAX (M3_IP_MTU+14u)
#define M3_NWM_MAX (M3_ETH_MAX+10u) /* NWM2 + MAC14 + SNAP8 + IP1500. */
#define M3_IP_TX_SLOTS 4u
typedef enum {
    M3_FRAME_OK, M3_FRAME_ARGUMENT, M3_FRAME_SIZE, M3_FRAME_HEADER,
    M3_FRAME_LENGTH, M3_FRAME_TRUNCATED, M3_FRAME_SNAP,
    M3_FRAME_EXTENT, M3_FRAME_PADDING
} M3FrameCheck;
typedef struct {
    M3FrameCheck check;
    uint16_t declared,available,ethertype;
    uint8_t padding;
    bool length_present,llc_snap,snap_valid;
} M3FrameInfo;
/* Parse fixed NWM2/802.3/LLC framing. Either no surplus, or only zero padding
 * to Ethernet60 + NWM2. No FCS, DIX, aggregation or alternate-header guessing.
 * SNAP means a bounded envelope with unsupported LLC or SNAP OUI: discard,
 * never deliver to IP/auth. OK requires RFC1042 SNAP and a decoded EtherType.
 * Public metadata contains lengths/type/predicates, never payload/address bytes. */
M3FrameCheck m3_nwm_frame(const uint8_t *,size_t,M3FrameInfo *);
const char *m3_frame_check_name(M3FrameCheck);
typedef struct {
    bool started,ready,lease_obtained,stopped,address_cleared;
    uint8_t lease[4],dhcp_state,dhcp_state_before_stop;
    uint16_t dhcp_states_seen;
    uint32_t rx_frames,rx_bytes,rx_dropped,tx_queued,tx_submitted,tx_bytes,tx_discarded,tx_full;
    uint32_t arp_received,icmp_received,udp_received;
    uint32_t mem_used,mem_high,pbuf_used,pbuf_high,udp_used,timeouts_used;
    uint32_t tcp_received,tcp_used,tcp_high,tcp_listen_used,tcp_seg_used,tcp_seg_high;
    uint8_t tx_depth,tx_high;
} M3IpResult;
/* One global lwIP core, ARM11 application context only. Input copied to bounded
 * pbuf pool; output callbacks copy to 4-slot queue and never call radio/filesystem.
 * Peek borrows head until submitted/stop. Caller supplies monotonically advancing
 * milliseconds, handles radio credit deadline, and stops on link loss/cancel. */
bool m3_ip_start(const uint8_t mac[6],uint32_t random_seed,uint32_t now_ms);
void m3_ip_tick(uint32_t now_ms);
void m3_ip_input(const uint8_t *,size_t);
const uint8_t *m3_ip_tx_peek(size_t *);
void m3_ip_tx_submitted(void);
void m3_ip_stop(void);
const M3IpResult *m3_ip_result(void);
bool m3_eth_to_nwm(const uint8_t *,size_t,uint8_t *,size_t *);
bool m3_nwm_to_eth(const uint8_t *,size_t,uint8_t *,size_t *);
