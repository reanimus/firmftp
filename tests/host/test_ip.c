/* SPDX-License-Identifier: GPL-3.0-only */
#include "net_ip.h"
#include "ip_fixtures.h"
#include "lwip/netif.h"
#include "lwip/udp.h"
#include "lwip/mem.h"
#include "lwip/dhcp.h"
#include "lwip/prot/dhcp.h"
#include "lwip/stats.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static const uint8_t mac[6] = {2, 1, 2, 3, 4, 5};
static uint32_t now;
static void drain(void) {
  size_t n;
  while (net_ip_tx_peek(&n)) {
    net_ip_tx_submitted();
  }
}

static void clean(void) {
  net_ip_stop();
  const NetIpResult *r = net_ip_result();
  assert(r->stopped && r->address_cleared && !r->ready && !r->tx_depth);
  if (r->pbuf_used || r->udp_used || r->mem_used || r->timeouts_used > 8) {
    fprintf(stderr,
            "cleanup: pbuf=%u udp=%u heap=%u timers=%u\n",
            r->pbuf_used,
            r->udp_used,
            r->mem_used,
            r->timeouts_used);
  }
  assert(!r->pbuf_used && !r->udp_used && !r->mem_used &&
         r->timeouts_used <= 8);
}

static void conversion(void) {
  uint8_t eth[NET_ETH_MAX + 1] = {0}, wire[NET_ETH_MAX + 11], back[NET_ETH_MAX];
  for (size_t n = 14; n <= NET_ETH_MAX; n += NET_IP_MTU) {
    for (size_t i = 0; i < n; ++i) {
      eth[i] = (uint8_t)i;
    }
    eth[12] = 8;
    eth[13] = 0;
    size_t wn = sizeof(wire), bn = sizeof(back);
    assert(net_eth_to_nwm(eth, n, wire, &wn) && wn == n + 10);
    assert(net_nwm_to_eth(wire, wn, back, &bn) && bn == n &&
           !memcmp(eth, back, n));
    wire[1] = 2;
    bn = sizeof(back);
    assert(!net_nwm_to_eth(wire, wn, back, &bn) && !bn);
    wire[1] = 0;
    wire[15] ^= 1;
    bn = sizeof(back);
    assert(!net_nwm_to_eth(wire, wn, back, &bn));
  }
  size_t n = sizeof(wire);
  assert(!net_eth_to_nwm(eth, sizeof(eth), wire, &n) && !n);
  n = sizeof(wire);
  assert(!net_eth_to_nwm(eth, 13, wire, &n));
  eth[12] = 0x86;
  eth[13] = 0xdd;
  n = sizeof(wire);
  assert(!net_eth_to_nwm(eth, 60, wire, &n));
  eth[12] = 8;
  eth[13] = 6;
  n = 69;
  assert(!net_eth_to_nwm(eth, 60, wire, &n));
}

static void full_mtu_regression(void) {
  // Independent NWM fixture: 2-byte NWM + 14-byte MAC + 8-byte SNAP
  // + full 1500-byte IPv4 packet. M4-002 logged size1524, not its contents.
  uint8_t wire[1525] = {0}, out[1515] = {0};
  NetFrameInfo f;
  wire[14] = 5;
  wire[15] = 228; /* 1508: IP1500 + SNAP8. */
  memcpy(wire + 16, (uint8_t[]){0xaa, 0xaa, 3, 0, 0, 0, 8, 0}, 8);
  for (unsigned i = 0; i < 1500; ++i) {
    wire[24 + i] = (uint8_t)(i * 73 + 19);
  }
  assert(NET_ETH_MAX == 1514 && NET_NWM_MAX == 1524);
  for (size_t size = 1516; size <= 1524; ++size) {
    size_t n = sizeof(out);
    assert(net_nwm_frame(wire, size, &f) ==
           (size == 1524 ? NET_FRAME_OK : NET_FRAME_TRUNCATED));
    assert(net_nwm_to_eth(wire, size, out, &n) == (size == 1524));
    if (size == 1524) {
      assert(n == 1514 && !memcmp(out + 14, wire + 24, 1500));
      assert(out[1514] == 0);
    } else {
      assert(!n);
    }
  }
  size_t n = 1513;
  assert(!net_nwm_to_eth(wire, 1524, out, &n) && !n);
  assert(net_nwm_frame(wire, 1525, &f) == NET_FRAME_SIZE && f.length_present &&
         f.declared == 1508 && f.available == 1509);
  wire[15] = 229;
  assert(net_nwm_frame(wire, 1524, &f) == NET_FRAME_LENGTH);
  wire[15] = 227;
  assert(net_nwm_frame(wire, 1524, &f) == NET_FRAME_EXTENT);
  wire[15] = 228;
  wire[1] = 2;
  assert(net_nwm_frame(wire, 1524, &f) == NET_FRAME_HEADER);
  wire[1] = 0;
  wire[19] = 1;
  assert(net_nwm_frame(wire, 1524, &f) == NET_FRAME_SNAP);
}

static void short_frame_regression(void) {
  // Synthetic 802.3/SNAP ARP with zero Ethernet minimum-frame padding.
  // M3-003 logged size62 only; this is a hypothesis, not a captured header.
  uint8_t arp[60], wire[64] = {0}, out[64];
  size_t bytes = ipt_arp(arp, mac, false);
  size_t wn = sizeof(wire), n = sizeof(out);
  assert(net_eth_to_nwm(arp, bytes, wire, &wn) && wn == 52);
  assert(net_nwm_to_eth(wire, 62, out, &n) && n == bytes &&
         !memcmp(out, arp, bytes));
  NetFrameInfo f;
  assert(net_nwm_frame(wire, 62, &f) == NET_FRAME_OK);
  assert(f.length_present && f.snap_valid && f.declared == 36 &&
         f.available == 46 && f.padding == 10 && f.ethertype == 0x806);
  n = bytes;
  assert(net_nwm_to_eth(wire, 62, out, &n) &&
         n == bytes); /* Capacity excludes padding. */
  n = bytes - 1;
  assert(!net_nwm_to_eth(wire, 62, out, &n) && !n);
  for (size_t size = 0; size < 52; ++size) {
    assert(net_nwm_frame(wire, size, &f) != NET_FRAME_OK);
  }
  assert(net_nwm_frame(wire, 51, &f) == NET_FRAME_TRUNCATED);
  for (size_t size = 53; size <= 64; ++size) {
    if (size != 62) {
      assert(net_nwm_frame(wire, size, &f) == NET_FRAME_EXTENT);
    }
  }
  for (size_t at = 52; at < 62; ++at) {
    wire[at] = 1;
    assert(net_nwm_frame(wire, 62, &f) == NET_FRAME_PADDING);
    wire[at] = 0;
  }
  wire[1] = 0x80;
  assert(net_nwm_frame(wire, 62, &f) == NET_FRAME_HEADER && !f.length_present);
  wire[1] = 0;
  wire[16] = 0;
  assert(net_nwm_frame(wire, 62, &f) == NET_FRAME_SNAP && !f.snap_valid &&
         !f.ethertype);
  wire[16] = 0xaa;
  wire[14] = 8;
  wire[15] = 6;
  assert(net_nwm_frame(wire, 62, &f) == NET_FRAME_LENGTH); /* No DIX guess. */
  wire[14] = 0;
  wire[15] = 7;
  assert(net_nwm_frame(wire, 62, &f) == NET_FRAME_LENGTH);
  assert(net_nwm_frame(NULL, 62, &f) == NET_FRAME_ARGUMENT &&
         !f.length_present && !f.snap_valid && !f.ethertype && !f.padding);
  assert(net_nwm_frame(wire, 62, NULL) == NET_FRAME_ARGUMENT);
  // Every legal declared length/padding boundary, bounded zero-only surplus.
  for (unsigned len = 8; len <= 46; ++len) {
    memset(wire, 0, sizeof(wire));
    wire[15] = (uint8_t)len;
    memcpy(wire + 16, (uint8_t[]){0xaa, 0xaa, 3, 0, 0, 0, 8, 0}, 8);
    assert(!net_nwm_frame(wire, 62, &f) && f.padding == 46 - len);
    n = sizeof(out);
    assert(net_nwm_to_eth(wire, 62, out, &n) && n == len + 6);
  }
}

static void unsupported_protocols(void) {
  uint8_t wire[62] = {0}, out[64];
  NetFrameInfo f;
  wire[15] = 46;
  memcpy(wire + 16, (uint8_t[]){0x42, 0x42, 3}, 3);
  assert(net_nwm_frame(wire, sizeof(wire), &f) == NET_FRAME_SNAP &&
         !f.llc_snap && !f.snap_valid && !f.ethertype);
  size_t n = sizeof(out);
  assert(!net_nwm_to_eth(wire, sizeof(wire), out, &n) && !n);
  // Never reinterpret an unknown SNAP OUI as IP or EAPOL.
  memcpy(
      wire + 16, (uint8_t[]){0xaa, 0xaa, 3, 0x12, 0x34, 0x56, 0x88, 0x8e}, 8);
  assert(net_nwm_frame(wire, sizeof(wire), &f) == NET_FRAME_SNAP &&
         f.llc_snap && !f.snap_valid && !f.ethertype);
  n = sizeof(out);
  assert(!net_nwm_to_eth(wire, sizeof(wire), out, &n) && !n);
  // Bad envelopes cannot use unsupported-protocol dispatch to bypass bounds.
  wire[15] = 47;
  assert(net_nwm_frame(wire, 62, &f) == NET_FRAME_TRUNCATED);
  wire[15] = 45;
  assert(net_nwm_frame(wire, 61, &f) == NET_FRAME_SNAP);
  wire[60] = 1;
  wire[15] = 36;
  assert(net_nwm_frame(wire, 62, &f) == NET_FRAME_PADDING);
  assert(net_nwm_frame(wire, 61, &f) == NET_FRAME_EXTENT);
  // Common LLC needs three bytes; SNAP specifically still needs eight.
  for (unsigned length = 0; length < 8; ++length) {
    memset(wire, 0, sizeof(wire));
    wire[15] = (uint8_t)length;
    memcpy(wire + 16, (uint8_t[]){0x42, 0x42, 3}, 3);
    assert(net_nwm_frame(wire, 16 + length, &f) ==
           (length < 3 ? NET_FRAME_SIZE : NET_FRAME_SNAP));
    assert(net_nwm_frame(wire, 62, &f) ==
           (length < 3 ? NET_FRAME_LENGTH : NET_FRAME_SNAP));
    memcpy(wire + 16, (uint8_t[]){0xaa, 0xaa, 3}, 3);
    assert(net_nwm_frame(wire, 16 + length, &f) ==
           (length < 3 ? NET_FRAME_SIZE : NET_FRAME_LENGTH));
  }
  assert(net_nwm_frame(NULL, 62, &f) == NET_FRAME_ARGUMENT &&
         !f.length_present && !f.llc_snap && !f.snap_valid && !f.ethertype);
}

static void exchange(bool conflict) {
  assert(net_ip_start(mac, 0x12345678, now, NULL));
  assert(!net_ip_start(mac, 1, now, NULL));
  size_t n;
  const uint8_t *p = net_ip_tx_peek(&n);
  assert(p && ipt_dhcp_type(p, n) == 1);
  uint8_t xid[4], reply[600];
  memcpy(xid, p + 46, 4);
  net_ip_tx_submitted();
  size_t bytes = ipt_reply(reply, mac, xid, 2);
  reply[46] ^= 1;
  net_ip_input(reply, bytes);
  assert(!net_ip_tx_peek(&n) && !net_ip_result()->ready);
  reply[46] ^= 1;
  net_ip_input(reply, bytes);
  p = net_ip_tx_peek(&n);
  assert(p && ipt_dhcp_type(p, n) == 3 && !memcmp(p + 46, xid, 4));
  net_ip_tx_submitted();
  bytes = ipt_reply(reply, mac, xid, 5);
  net_ip_input(reply, bytes);
  assert(
      !net_ip_result()->ready); /* Address conflict detection precedes use. */
  if (conflict) {
    uint8_t a[60];
    net_ip_input(a, ipt_arp(a, mac, true));
    bool declined = false;
    while ((p = net_ip_tx_peek(&n))) {
      if (ipt_dhcp_type(p, n) == 4) {
        declined = true;
      }
      net_ip_tx_submitted();
    }
    assert(declined && !net_ip_result()->ready &&
           !net_ip_result()->lease_obtained);
    clean();
    return;
  }
  unsigned probes = 0;
  for (unsigned i = 0; i < 750 && !net_ip_result()->ready; ++i) {
    now += 20;
    net_ip_tick(now);
    while ((p = net_ip_tx_peek(&n))) {
      if (n >= 42 && p[13] == 6) {
        ++probes;
      }
      net_ip_tx_submitted();
    }
  }
  if (!net_ip_result()->ready || probes < 3) {
    fprintf(stderr,
            "DHCP state=%u ready=%u probes=%u now=%u tx=%u udp=%u\n",
            net_ip_result()->dhcp_state,
            net_ip_result()->ready,
            probes,
            now,
            net_ip_result()->tx_queued,
            net_ip_result()->udp_received);
  }
  assert(net_ip_result()->ready && net_ip_result()->lease_obtained &&
         probes >= 3);
  assert(!memcmp(net_ip_result()->lease, ipt_lease, 4));
  assert(!net_ip_result()->pbuf_used && net_ip_result()->udp_used == 1);
}

// A valid outer Ethernet header does not guarantee a complete protocol body.
// Check explicit rejection counters: short reads can stay inside pool storage
// and therefore need not trigger ASan even though they exceed packet length.
static void truncated_protocol_headers(void) {
  uint8_t frame[60] = {0};
  memcpy(frame, mac, 6);
  memcpy(frame + 6, ipt_server_mac, 6);
  frame[12] = 8;
  frame[13] = 6;
  for (unsigned body = 1; body < 28; ++body) {
    unsigned errors = lwip_stats.etharp.lenerr;
    net_ip_input(frame, 14 + body);
    assert(lwip_stats.etharp.lenerr == errors + 1);
  }
  frame[13] = 0;
  frame[14] = 0x45;
  for (unsigned body = 1; body < 20; ++body) {
    unsigned errors = lwip_stats.ip.lenerr;
    net_ip_input(frame, 14 + body);
    assert(lwip_stats.ip.lenerr == errors + 1);
  }
  assert(net_ip_result()->ready && !net_ip_result()->pbuf_used);
}

static void renewal_address_change(void) {
  exchange(false);
  struct dhcp *client = netif_dhcp_data(netif_default);
  assert(client->flags & DHCP_FLAG_EXTERNAL_MEM);
  uint8_t reply[600], transaction[4];
  const uint8_t next_address[4] = {192, 0, 2, 43};
  for (unsigned pass = 0; pass < 2; ++pass) {
    assert(dhcp_renew(netif_default) == ERR_OK);
    uint32_t xid = lwip_htonl(client->xid);
    memcpy(transaction, &xid, sizeof(transaction));
    drain();
    size_t size = ipt_reply(reply, mac, transaction, 5);
    memcpy(reply + 58, next_address, 4);  // BOOTP yiaddr; UDP checksum is zero.
    net_ip_input(reply, size);
    if (!pass) {
      assert(client->state == DHCP_STATE_CHECKING);
      assert(!net_ip_result()->ready);
      assert(memcmp(&netif_ip4_addr(netif_default)->addr, next_address, 4));
      for (unsigned i = 0; i < 750 && !net_ip_result()->ready; ++i) {
        now += 20;
        net_ip_tick(now);
        drain();
      }
    }
    // Renewing the already checked address must not restart ACD.
    assert(client->state == DHCP_STATE_BOUND && net_ip_result()->ready);
    assert(!memcmp(net_ip_result()->lease, next_address, 4));
    assert(!memcmp(&client->acd.ipaddr.addr, next_address, 4));
  }
  clean();
}

static void traffic(void) {
  truncated_protocol_headers();
  uint8_t arp[60];
  size_t bytes = ipt_arp(arp, mac, false), n;
  net_ip_input(arp, bytes);
  const uint8_t *p = net_ip_tx_peek(&n);
  assert(p && n >= 42 && p[21] == 2 && !memcmp(p, ipt_server_mac, 6));
  net_ip_tx_submitted();
  uint8_t echo[59] = {0};
  memcpy(echo, mac, 6);
  memcpy(echo + 6, ipt_server_mac, 6);
  echo[12] = 8;
  uint8_t *ip = echo + 14, *icmp = ip + 20;
  ip[0] = 0x45;
  ipt_be16(ip + 2, 45);
  ip[8] = 64;
  ip[9] = 1;
  memcpy(ip + 12, ipt_server, 4);
  memcpy(ip + 16, ipt_lease, 4);
  ipt_be16(ip + 10, ipt_sum(ip, 20));
  icmp[0] = 8;
  icmp[5] = 42;
  icmp[7] = 1;
  for (unsigned i = 8; i < 25; ++i) {
    icmp[i] = (uint8_t)i;
  }
  ipt_be16(icmp + 2, ipt_sum(icmp, 25));
  net_ip_input(echo, sizeof(echo));
  p = net_ip_tx_peek(&n);
  assert(p && n == sizeof(echo) && p[34] == 0 && !ipt_sum(p + 34, 25));
  assert(!memcmp(p + 26, ipt_lease, 4) && !memcmp(p + 30, ipt_server, 4) &&
         !memcmp(p + 42, echo + 42, 17));
  net_ip_tx_submitted();
  // Actual lwIP full-MTU ICMP request/reply, not only frame conversion.
  uint8_t large[NET_ETH_MAX] = {0};
  memcpy(large, echo, sizeof(echo));
  ip = large + 14;
  icmp = ip + 20;
  ipt_be16(ip + 2, NET_IP_MTU);
  ipt_be16(ip + 10, 0);
  ipt_be16(ip + 10, ipt_sum(ip, 20));
  ipt_be16(icmp + 2, 0);
  ipt_be16(icmp + 2, ipt_sum(icmp, NET_IP_MTU - 20));
  net_ip_input(large, sizeof(large));
  p = net_ip_tx_peek(&n);
  assert(p && n == 1514 && p[34] == 0 && !ipt_sum(p + 34, 1480));
  uint8_t full_wire[NET_NWM_MAX];
  size_t full_n = sizeof(full_wire);
  assert(net_eth_to_nwm(p, n, full_wire, &full_n) && full_n == 1524);
  net_ip_tx_submitted();
  for (unsigned i = 0; i < 5; ++i) {
    net_ip_input(arp, bytes);
  }
  assert(net_ip_result()->tx_depth == 4 && net_ip_result()->tx_full == 1 &&
         !net_ip_result()->pbuf_used);
  clean();
  assert(net_ip_result()->tx_discarded == 4);
  if (!net_ip_result()->static_address) {
    assert(net_ip_result()->dhcp_state_before_stop == 10 &&
           net_ip_result()->dhcp_state == 0);
    assert((net_ip_result()->dhcp_states_seen &
            ((1 << 6) | (1 << 1) | (1 << 8) | (1 << 10))) ==
           ((1 << 6) | (1 << 1) | (1 << 8) | (1 << 10)));
  }
  net_ip_input(echo, sizeof(echo));
  assert(!net_ip_tx_peek(&n)); /* Closed link cannot transmit. */
}

static NetIpConfig static_config(void) {
  return (NetIpConfig){.manual = true,
                       .address = {192, 0, 2, 42},
                       .netmask = {255, 255, 255, 0},
                       .gateway = {192, 0, 2, 1}};
}

static void static_start(bool gateway) {
  NetIpConfig config = static_config();
  if (!gateway) {
    memset(config.gateway, 0, 4);
  }
  now += 10000;
  assert(net_ip_start(mac, 1234, now, &config));
  assert(!net_ip_result()->ready && !net_ip_result()->udp_used);
  // The implementation owns a copy, not a pointer into the caller's buffer.
  memset(&config, 0xff, sizeof(config));
  unsigned probes = 0;
  for (unsigned i = 0; i < 750 && !net_ip_result()->ready; ++i) {
    now += 20;
    net_ip_tick(now);
    size_t size;
    const uint8_t *packet;
    while ((packet = net_ip_tx_peek(&size))) {
      assert(!ipt_dhcp_type(packet, size));
      if (size >= 42 && packet[13] == 6 &&
          !memcmp(packet + 28, (uint8_t[4]){0}, 4)) {
        ++probes;
      }
      net_ip_tx_submitted();
    }
  }
  assert(probes == 3 && net_ip_result()->ready &&
         net_ip_result()->lease_obtained && net_ip_result()->static_address &&
         !net_ip_result()->address_conflict && !net_ip_result()->udp_used &&
         !net_ip_result()->dhcp_state &&
         !memcmp(net_ip_result()->lease, ipt_lease, 4));
  assert(!memcmp(&netif_ip4_netmask(netif_default)->addr,
                 (uint8_t[]){255, 255, 255, 0},
                 4));
  assert(!memcmp(&netif_ip4_gw(netif_default)->addr,
                 gateway ? ipt_server : (uint8_t[4]){0},
                 4));
}

static void static_route(bool gateway) {
  // Off-subnet traffic must ARP for the configured router, not the remote IP.
  struct udp_pcb *sender = udp_new();
  struct pbuf *payload = pbuf_alloc(PBUF_TRANSPORT, 1, PBUF_RAM);
  assert(sender && payload);
  *(uint8_t *)payload->payload = 42;
  ip_addr_t remote;
  IP_ADDR4(&remote, 198, 51, 100, 1);
  err_t error = udp_sendto(sender, payload, &remote, 1234);
  assert(error == (gateway ? ERR_OK : ERR_RTE));
  size_t size;
  const uint8_t *packet = net_ip_tx_peek(&size);
  if (gateway) {
    assert(packet && size >= 42 && packet[13] == 6 && packet[21] == 1 &&
           !memcmp(packet + 38, ipt_server, 4));
  } else {
    assert(!packet);
  }
  drain();
  pbuf_free(payload);
  udp_remove(sender);
  // Resolve the pending router packet before the ordinary ICMP/queue tests.
  uint8_t arp[60];
  net_ip_input(arp, ipt_arp(arp, mac, false));
  drain();
}

static void static_tests(void) {
  for (unsigned gateway = 0; gateway < 2; ++gateway) {
    static_start(gateway != 0);
    static_route(gateway != 0);
    traffic();
  }
  NetIpConfig config = static_config();
  config.netmask[1] = 0;
  assert(!net_ip_start(mac, 1, now, &config));
  config = static_config();
  assert(net_ip_start(mac, 1, now, &config));
  uint8_t arp[60];
  net_ip_input(arp, ipt_arp(arp, mac, true));
  assert(net_ip_result()->address_conflict && !net_ip_result()->ready &&
         !net_ip_result()->lease_obtained);
  clean();
  // Retry succeeds when the conflicting peer has gone away. Continued conflict
  // during service revokes the address after lwIP's first defensive
  // announcement.
  static_start(true);
  net_ip_input(arp, ipt_arp(arp, mac, true));
  drain();
  net_ip_input(arp, ipt_arp(arp, mac, true));
  assert(net_ip_result()->address_conflict && !net_ip_result()->ready &&
         ip4_addr_isany_val(*netif_ip4_addr(netif_default)));
  clean();
  // Cancellation while still probing also releases the ACD state cleanly.
  assert(net_ip_start(mac, 1, now, &config));
  clean();
}

static void expect_idle_announcement(void) {
  size_t size;
  const uint8_t *packet = net_ip_tx_peek(&size);
  assert(packet && size == 42);
  assert(!memcmp(packet, (uint8_t[]){255, 255, 255, 255, 255, 255}, 6));
  assert(!memcmp(packet + 6, mac, 6));
  assert(!memcmp(packet + 12, (uint8_t[]){8, 6, 0, 1, 8, 0, 6, 4, 0, 1}, 10));
  assert(!memcmp(packet + 22, mac, 6));
  assert(!memcmp(packet + 28, net_ip_result()->lease, 4));
  assert(!memcmp(packet + 32, (uint8_t[6]){0}, 6));
  assert(!memcmp(packet + 38, net_ip_result()->lease, 4));
}

static void idle_announcements(bool manual) {
  if (manual) {
    static_start(false);  // No gateway is required.
  } else {
    exchange(false);
  }
  // Allow ACD's second announcement to finish before measuring idle time.
  for (unsigned i = 0; i < 30; ++i) {
    now += 100;
    net_ip_tick(now);
    drain();
  }
  uint8_t arp[60];
  size_t bytes = ipt_arp(arp, mac, false);
  net_ip_input(arp, bytes);
  drain();  // Ordinary outgoing traffic starts a fresh idle interval.
  assert(!net_ip_result()->idle_announcements_queued);
  now += 9999;
  net_ip_tick(now);
  assert(!net_ip_result()->idle_announcements_queued);
  ++now;
  net_ip_tick(now);
  expect_idle_announcement();
  assert(net_ip_result()->idle_announcements_queued == 1);
  // Pending output, even just one frame, suppresses additional announcements.
  now += 30000;
  net_ip_tick(now);
  expect_idle_announcement();
  assert(net_ip_result()->tx_depth == 1 &&
         net_ip_result()->idle_announcements_queued == 1);
  drain();
  now += 9000;
  net_ip_tick(now);
  net_ip_input(arp, bytes);
  drain();
  now += 9999;
  net_ip_tick(now);
  assert(net_ip_result()->idle_announcements_queued == 1);
  ++now;
  net_ip_tick(now);
  expect_idle_announcement();
  drain();
  // Receive-only broadcasts cannot indefinitely suppress uplink traffic.
  memset(arp + 38, 0, 4);  // An unrelated ARP target: no reply is sent.
  for (unsigned i = 0; i < 10; ++i) {
    now += 1000;
    net_ip_tick(now);
    net_ip_input(arp, bytes);
  }
  expect_idle_announcement();
  drain();
  assert(net_ip_result()->idle_announcements_queued == 3 &&
         net_ip_result()->ready);
  // Exhaust the real lwIP heap, including fragments too small for a pbuf.
  // Failure must remain best-effort and rate-limited, without losing readiness.
  void *allocations[1024];
  size_t allocation_count = 0;
  for (size_t size = 1024; size >= 16; size /= 2) {
    void *allocation;
    while ((allocation = mem_malloc(size))) {
      assert(allocation_count < 1024);
      allocations[allocation_count++] = allocation;
    }
  }
  now += 10000;
  net_ip_tick(now);
  assert(net_ip_result()->idle_announcements_failed == 1 &&
         net_ip_result()->ready && !net_ip_result()->tx_depth);
  for (unsigned i = 0; i < 100; ++i) {
    net_ip_tick(++now);
  }
  assert(net_ip_result()->idle_announcements_failed == 1);
  while (allocation_count) {
    mem_free(allocations[--allocation_count]);
  }
  now += 9900;
  net_ip_tick(now);
  expect_idle_announcement();
  assert(net_ip_result()->idle_announcements_queued == 4);
  // Stop discards the pending announcement; no later tick can send it.
  clean();
  now += 20000;
  net_ip_tick(now);
  assert(!net_ip_result()->tx_depth &&
         net_ip_result()->idle_announcements_queued == 4);
}

static void fuzz(void) {
  now += 10000;
  assert(net_ip_start(mac, 123, now, NULL));
  drain();
  uint32_t seed = 42;
  for (unsigned i = 0; i < 20000; ++i) {
    seed = 1664525 * seed + 1013904223;
    size_t n = seed % 1600;
    uint8_t *p = malloc(n ? n : 1);
    assert(p);
    for (size_t j = 0; j < n; ++j) {
      seed = 1664525 * seed + 1013904223;
      p[j] = (uint8_t)(seed >> 24);
    }
    if (n >= 14) {
      memcpy(p, mac, 6);
      p[12] = 8;
      p[13] = (i & 1) ? 0 : 6;
    }
    net_ip_input(p, n);
    uint8_t out[NET_ETH_MAX];
    size_t cap = sizeof(out);
    (void)net_nwm_to_eth(p, n, out, &cap);
    free(p);
    drain();
    assert(!net_ip_result()->pbuf_used && net_ip_result()->mem_used < 16384);
  }
  clean();
}

static void invalid_lease(void) {
  now += 10000;
  assert(net_ip_start(mac, 1234, now, NULL));
  size_t n;
  const uint8_t *p = net_ip_tx_peek(&n);
  assert(p && ipt_dhcp_type(p, n) == 1);
  uint8_t xid[4], reply[600];
  memcpy(xid, p + 46, 4);
  net_ip_tx_submitted();
  size_t bytes = ipt_reply(reply, mac, xid, 2);
  net_ip_input(reply, bytes);
  drain();
  bytes = ipt_reply(reply, mac, xid, 5);
  memcpy(reply + 58, (uint8_t[]){127, 0, 0, 42}, 4);
  net_ip_input(reply, bytes);
  for (unsigned i = 0; i < 600; ++i) {
    now += 20;
    net_ip_tick(now);
    drain();
  }
  assert(!net_ip_result()->ready && !net_ip_result()->lease_obtained);
  assert(!net_ip_result()->idle_announcements_queued &&
         !net_ip_result()->idle_announcements_failed);
  clean();
}

int main(void) {
  assert(!net_ip_start(NULL, 1, 0, NULL));
  assert(!net_ip_start((uint8_t[]){1, 0, 0, 0, 0, 0}, 1, 0, NULL));
  conversion();
  full_mtu_regression();
  short_frame_regression();
  unsupported_protocols();
  now = UINT32_MAX - 2000;
  exchange(false);
  traffic();
  now += 10000;
  exchange(true);
  static_tests();
  // Cross the monotonic 32-bit wrap during the idle interval, then reconnect
  // with a different addressing mode and fresh counters/timing.
  now = UINT32_MAX - 25000;
  idle_announcements(false);
  idle_announcements(true);
  exchange(false);
  traffic();
  invalid_lease();
  renewal_address_change();
  fuzz();
  puts(
      "lwIP host: DHCP wire exchange, wraparound timers, ACD conflict, "
      "ARP/ICMP, bounded queue, link cleanup and 20000 malformed Ethernet "
      "inputs passed");
}
