/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "net_config.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define NET_IP_MTU 1500u
#define NET_ETH_MAX (NET_IP_MTU + 14u)
#define NET_NWM_MAX (NET_ETH_MAX + 10u) /* NWM2 + MAC14 + SNAP8 + IP1500. */
#define NET_IP_TX_SLOTS 4u
// Derive a nonzero, noncryptographic lwIP seed without exposing raw private
// entropy. The caller retains/clears entropy; failure clears *seed.
bool net_ip_seed_from_entropy(const uint8_t entropy[32], uint32_t *seed);
typedef enum {
  NET_FRAME_OK,
  NET_FRAME_ARGUMENT,
  NET_FRAME_SIZE,
  NET_FRAME_HEADER,
  NET_FRAME_LENGTH,
  NET_FRAME_TRUNCATED,
  NET_FRAME_SNAP,
  NET_FRAME_EXTENT,
  NET_FRAME_PADDING
} NetFrameCheck;

typedef struct {
  NetFrameCheck check;
  uint16_t declared;
  uint16_t available;
  uint16_t ethertype;
  uint8_t padding;
  bool length_present;
  bool llc_snap;
  bool snap_valid;
} NetFrameInfo;

// Parse fixed NWM2/802.3/LLC framing. Either no surplus, or only zero padding
// to Ethernet60 + NWM2. No FCS, DIX, aggregation or alternate-header guessing.
// SNAP means a bounded envelope with unsupported LLC or SNAP OUI: discard,
// never deliver to IP/auth. OK requires RFC1042 SNAP and a decoded EtherType.
// Public metadata contains lengths/type/predicates, never payload/address
// bytes.
NetFrameCheck net_nwm_frame(const uint8_t *p,
                            size_t n,
                            NetFrameInfo *frame_info);
const char *net_frame_check_name(NetFrameCheck check);
typedef struct {
  bool static_address;
  bool address_conflict;
  bool started;
  bool ready;
  // Historical diagnostic name: true for either a lease or a checked static IP.
  bool lease_obtained;
  bool stopped;
  bool address_cleared;
  uint8_t lease[4];
  uint8_t dhcp_state;
  uint8_t dhcp_state_before_stop;
  uint16_t dhcp_states_seen;
  uint32_t rx_frames;
  uint32_t rx_bytes;
  uint32_t rx_dropped;
  uint32_t tx_queued;
  uint32_t tx_submitted;
  uint32_t tx_bytes;
  uint32_t tx_discarded;
  uint32_t tx_full;
  // Best-effort idle ARP announcements; queued does not imply radio delivery.
  uint32_t idle_announcements_queued;
  uint32_t idle_announcements_failed;
  uint32_t arp_received;
  uint32_t icmp_received;
  uint32_t udp_received;
  uint32_t mem_used;
  uint32_t mem_high;
  uint32_t pbuf_used;
  uint32_t pbuf_high;
  uint32_t udp_used;
  uint32_t timeouts_used;
  uint32_t tcp_received;
  uint32_t tcp_used;
  uint32_t tcp_high;
  uint32_t tcp_listen_used;
  uint32_t tcp_seg_used;
  uint32_t tcp_seg_high;
  uint8_t tx_depth;
  uint8_t tx_high;
} NetIpResult;

// One global lwIP core, ARM11 application context only. Input copied to bounded
// pbuf pool; output callbacks copy to 4-slot queue and never call
// radio/filesystem. Peek borrows head until submitted/stop. Caller supplies
// monotonically advancing milliseconds, handles radio credit deadline, and
// stops on link loss/cancel.
// Config is copied on start; NULL selects DHCP. Static IP is not ready until
// ACD completes. A conflict revokes readiness and requires stop/restart.
bool net_ip_start(const uint8_t mac[6],
                  uint32_t seed,
                  uint32_t now_ms,
                  const NetIpConfig *config);
/** Run timers and queue a best-effort ARP announcement after 10 s without TX.
 * Only a ready, empty output queue is eligible. No reply or gateway is needed;
 * silence never invalidates the address. All output uses normal radio gating.
 */
void net_ip_tick(uint32_t now_ms);
void net_ip_input(const uint8_t *p, size_t n);

/** Borrow the queued head without consuming it; valid until submitted or stop.
 */
const uint8_t *net_ip_tx_peek(size_t *n);

/** Release the head only after the radio transport accepted the whole frame. */
void net_ip_tx_submitted(void);
void net_ip_stop(void);

typedef enum {
  NET_MDNS_OFF,
  NET_MDNS_PROBING,
  NET_MDNS_READY,
  NET_MDNS_CONFLICT,
  NET_MDNS_FAILED
} NetMdnsState;

typedef struct {
  NetMdnsState state;
  char hostname[64];
  uint16_t port;
} NetMdnsResult;

/** Advertise an already listening FTP server on this ready interface.
 * Application context only. Copies hostname; empty disables discovery. Failure
 * is nonfatal to FTP and is reported in the result. One bounded responder and
 * service are owned until stop, address loss or a name conflict. The shared
 * lwIP mDNS UDP PCB remains allocated after first use for the boot lifetime.
 */
void net_ip_mdns_start(const char *hostname, uint16_t port);
/** Remove discovery and all borrowed timers/packets before stopping FTP. */
void net_ip_mdns_stop(void);
const NetMdnsResult *net_ip_mdns_result(void);
const NetIpResult *net_ip_result(void);
bool net_eth_to_nwm(const uint8_t *p, size_t n, uint8_t *out, size_t *size);
bool net_nwm_to_eth(const uint8_t *p, size_t n, uint8_t *out, size_t *size);
