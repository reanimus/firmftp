/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "net_ip.h"
#include "tcp_diag.h"
#include "ftp.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/dhcp.h"
#include "lwip/etharp.h"
#include "lwip/timeouts.h"
#include "lwip/stats.h"
#include "netif/ethernet.h"
#include <string.h>

static struct netif interface;
static struct dhcp client;
static NetIpResult result;
static uint8_t tx[NET_IP_TX_SLOTS][NET_ETH_MAX];
static uint16_t lengths[NET_IP_TX_SLOTS];
static unsigned head;
static unsigned count;
static uint32_t milliseconds;
static uint32_t rng;
static bool initialized;
static bool active;
u32_t sys_now(void) {
  return milliseconds;
}

uint32_t net_ip_random(void) {
  // OS-random per-boot SNonce supplies seed. Only DHCP XID/ACD timing uses
  // this non-cryptographic expansion, never WPA, keys or TCP sequence numbers.
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return rng;
}

static void sample(void) {
  result.mem_used = lwip_stats.mem.used;
  result.mem_high = lwip_stats.mem.max;
  result.pbuf_used = lwip_stats.memp[MEMP_PBUF_POOL]->used;
  result.pbuf_high = lwip_stats.memp[MEMP_PBUF_POOL]->max;
  result.udp_used = lwip_stats.memp[MEMP_UDP_PCB]->used;
  result.timeouts_used = lwip_stats.memp[MEMP_SYS_TIMEOUT]->used;
  result.tcp_received = lwip_stats.tcp.recv;
  result.tcp_used = lwip_stats.memp[MEMP_TCP_PCB]->used;
  result.tcp_high = lwip_stats.memp[MEMP_TCP_PCB]->max;
  result.tcp_listen_used = lwip_stats.memp[MEMP_TCP_PCB_LISTEN]->used;
  result.tcp_seg_used = lwip_stats.memp[MEMP_TCP_SEG]->used;
  result.tcp_seg_high = lwip_stats.memp[MEMP_TCP_SEG]->max;
  result.arp_received = lwip_stats.etharp.recv;
  result.icmp_received = lwip_stats.icmp.recv;
  result.udp_received = lwip_stats.udp.recv;
  result.dhcp_state = client.state;
  if (client.state < 16) {
    result.dhcp_states_seen |= (uint16_t)(1u << client.state);
  }
  result.tx_depth = (uint8_t)count;
}

static void changed(struct netif *n) {
  const ip4_addr_t *ip = netif_ip4_addr(n);
  if (result.ready && (!netif_is_up(n) || !netif_is_link_up(n) ||
                       memcmp(result.lease, &ip->addr, 4))) {
    ftp_server_stop();
  }
  unsigned first = ip4_addr1(ip);
  result.ready = active && netif_is_up(n) && netif_is_link_up(n) &&
                 dhcp_supplied_address(n) && first > 0 && first != 127 &&
                 first < 224 && !ip4_addr_isbroadcast(ip, n);
  if (result.ready) {
    result.lease_obtained = true;
    memcpy(result.lease, &netif_ip4_addr(n)->addr, 4);
  }
}

static err_t output(struct netif *n, struct pbuf *packet) {
  (void)n;
  if (!active) {
    return ERR_IF;
  }
  if (packet->tot_len < 14 || packet->tot_len > NET_ETH_MAX) {
    return ERR_BUF;
  }
  if (count == NET_IP_TX_SLOTS) {
    ++result.tx_full;
    return ERR_MEM;
  }
  unsigned slot = (head + count) % NET_IP_TX_SLOTS;
  if (pbuf_copy_partial(packet, tx[slot], packet->tot_len, 0) !=
      packet->tot_len) {
    return ERR_BUF;
  }
  lengths[slot] = packet->tot_len;
  ++count;
  ++result.tx_queued;
  if (count > result.tx_high) {
    result.tx_high = (uint8_t)count;
  }
  result.tx_depth = (uint8_t)count;
  return ERR_OK;
}

static err_t init_interface(struct netif *n) {
  n->name[0] = 'w';
  n->name[1] = 'f';
  n->mtu = NET_IP_MTU;
  n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
  n->output = etharp_output;
  n->linkoutput = output;
  return ERR_OK;
}

bool net_ip_start(const uint8_t mac[6], uint32_t seed, uint32_t now_ms) {
  if (!mac || active || (mac[0] & 1)) {
    return false;
  }
  milliseconds = now_ms;
  rng = seed ? seed : 1;
  if (!initialized) {
    lwip_init();
    initialized = true;
  } else {
    sys_restart_timeouts(); /* Port was stopped; resume cyclic timers at this
                               clock epoch. */
  }
  memset(&result, 0, sizeof(result));
  memset(&interface, 0, sizeof(interface));
  memset(&client, 0, sizeof(client));
  head = count = 0;
  if (!netif_add(&interface,
                 IP4_ADDR_ANY4,
                 IP4_ADDR_ANY4,
                 IP4_ADDR_ANY4,
                 NULL,
                 init_interface,
                 ethernet_input)) {
    return false;
  }
  interface.hwaddr_len = 6;
  memcpy(interface.hwaddr, mac, 6);
  netif_set_status_callback(&interface, changed);
  netif_set_link_callback(&interface, changed);
  dhcp_set_struct(&interface, &client);
  netif_set_default(&interface);
  active = true;
  result.started = true;
  netif_set_up(&interface);
  netif_set_link_up(&interface);
  if (dhcp_start(&interface) != ERR_OK) {
    net_ip_stop();
    return false;
  }
  sample();
  return true;
}

void net_ip_tick(uint32_t now_ms) {
  milliseconds = now_ms;
  if (active) {
    sys_check_timeouts();
    changed(&interface);
    sample();
  }
}

void net_ip_input(const uint8_t *p, size_t n) {
  if (!active) {
    return;
  }
  if (!p || n < 14 || n > NET_ETH_MAX) {
    ++result.rx_dropped;
    return;
  }
  struct pbuf *packet = pbuf_alloc(PBUF_RAW, (u16_t)n, PBUF_POOL);
  if (!packet) {
    ++result.rx_dropped;
    sample();
    return;
  }
  if (pbuf_take(packet, p, (u16_t)n) != ERR_OK) {
    pbuf_free(packet);
    ++result.rx_dropped;
    return;
  }
  ++result.rx_frames;
  result.rx_bytes += (uint32_t)n;
  // Capture allocation high water before ethernet_input consumes/frees b.
  sample();
  if (interface.input(packet, &interface) != ERR_OK) {
    pbuf_free(packet);
    ++result.rx_dropped;
  }
  changed(&interface);
  sample();
}

const uint8_t *net_ip_tx_peek(size_t *n) {
  if (!n) {
    return NULL;
  }
  *n = count ? lengths[head] : 0;
  return count ? tx[head] : NULL;
}

void net_ip_tx_submitted(void) {
  if (!count) {
    return;
  }
  ++result.tx_submitted;
  result.tx_bytes += lengths[head];
  memset(tx[head], 0, lengths[head]);
  lengths[head] = 0;
  head = (head + 1) % NET_IP_TX_SLOTS;
  --count;
  result.tx_depth = (uint8_t)count;
}

void net_ip_stop(void) {
  ftp_server_stop();
  if (!active) {
    tcp_diag_stop();
    return;
  }
  result.dhcp_state_before_stop = client.state;
  // Close the port before callbacks: no DHCP release is transmitted after
  // link loss. Normal finite probe also stops without promising a release.
  active = false;
  tcp_diag_stop();
  netif_set_link_down(&interface);
  dhcp_release_and_stop(&interface);
  // DHCP release may allocate an ARP pending packet even when linkoutput
  // refuses transmission. Administrative down must clean ARP after it.
  netif_set_down(&interface);
  netif_set_addr(&interface, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
  netif_remove(&interface);
  result.tx_discarded += (uint32_t)count;
  head = count = 0;
  memset(tx, 0, sizeof(tx));
  memset(lengths, 0, sizeof(lengths));
  result.ready = false;
  result.stopped = true;
  result.address_cleared = ip4_addr_isany_val(*netif_ip4_addr(&interface));
  sample();
  memset(&client, 0, sizeof(client));
  memset(&interface, 0, sizeof(interface));
}

const NetIpResult *net_ip_result(void) {
  return &result;
}
