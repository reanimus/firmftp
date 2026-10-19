/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define NET_IP_MTU 1500u
#define NET_ETH_MAX (NET_IP_MTU+14u)
#define NET_NWM_MAX (NET_ETH_MAX+10u) /* NWM2 + MAC14 + SNAP8 + IP1500. */
#define NET_IP_TX_SLOTS 4u
typedef enum {
    NET_FRAME_OK, NET_FRAME_ARGUMENT, NET_FRAME_SIZE, NET_FRAME_HEADER,
    NET_FRAME_LENGTH, NET_FRAME_TRUNCATED, NET_FRAME_SNAP,
    NET_FRAME_EXTENT, NET_FRAME_PADDING
} NetFrameCheck;
typedef struct {
    NetFrameCheck check;
    uint16_t declared,available,ethertype;
    uint8_t padding;
    bool length_present,llc_snap,snap_valid;
} NetFrameInfo;
/* Parse fixed NWM2/802.3/LLC framing. Either no surplus, or only zero padding
 * to Ethernet60 + NWM2. No FCS, DIX, aggregation or alternate-header guessing.
 * SNAP means a bounded envelope with unsupported LLC or SNAP OUI: discard,
 * never deliver to IP/auth. OK requires RFC1042 SNAP and a decoded EtherType.
 * Public metadata contains lengths/type/predicates, never payload/address bytes. */
NetFrameCheck net_nwm_frame(const uint8_t *,size_t,NetFrameInfo *);
const char *net_frame_check_name(NetFrameCheck);
typedef struct {
    bool started,ready,lease_obtained,stopped,address_cleared;
    uint8_t lease[4],dhcp_state,dhcp_state_before_stop;
    uint16_t dhcp_states_seen;
    uint32_t rx_frames,rx_bytes,rx_dropped,tx_queued,tx_submitted,tx_bytes,tx_discarded,tx_full;
    uint32_t arp_received,icmp_received,udp_received;
    uint32_t mem_used,mem_high,pbuf_used,pbuf_high,udp_used,timeouts_used;
    uint32_t tcp_received,tcp_used,tcp_high,tcp_listen_used,tcp_seg_used,tcp_seg_high;
    uint8_t tx_depth,tx_high;
} NetIpResult;
/* One global lwIP core, ARM11 application context only. Input copied to bounded
 * pbuf pool; output callbacks copy to 4-slot queue and never call radio/filesystem.
 * Peek borrows head until submitted/stop. Caller supplies monotonically advancing
 * milliseconds, handles radio credit deadline, and stops on link loss/cancel. */
bool net_ip_start(const uint8_t mac[6],uint32_t random_seed,uint32_t now_ms);
void net_ip_tick(uint32_t now_ms);
void net_ip_input(const uint8_t *,size_t);
const uint8_t *net_ip_tx_peek(size_t *);
void net_ip_tx_submitted(void);
void net_ip_stop(void);
const NetIpResult *net_ip_result(void);
bool net_eth_to_nwm(const uint8_t *,size_t,uint8_t *,size_t *);
bool net_nwm_to_eth(const uint8_t *,size_t,uint8_t *,size_t *);
