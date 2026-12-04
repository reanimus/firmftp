/* SPDX-License-Identifier: GPL-3.0-only */
#include "net_ip.h"
#include "net_time.h"
#include "lwip/dns.h"
#include "tcp_diag.h"
#include "ftp.h"
#include "ftp_memory.h"
#include "wifi_auth.h"
#include "lwip/init.h"
#include "lwip/apps/mdns.h"
#include "lwip/netif.h"
#include "lwip/dhcp.h"
#include "lwip/acd.h"
#include "lwip/etharp.h"
#include "lwip/timeouts.h"
#include "lwip/stats.h"
#include "netif/ethernet.h"
#include <string.h>

// ARM11 application-owned buffers; no DMA or IPC. The arena is initialized
// once before lwIP, then individual owners reset their state on reconnect.
static FTP_WORK struct netif interface;
static FTP_WORK struct dhcp client;
static FTP_WORK struct acd static_acd;
static FTP_WORK NetIpConfig configuration;
static FTP_WORK NetIpResult result;
static FTP_WORK uint8_t tx[NET_IP_TX_SLOTS][NET_ETH_MAX];
static FTP_WORK uint16_t lengths[NET_IP_TX_SLOTS];
static unsigned head;
static unsigned count;
static uint32_t milliseconds;
// Normal uplink traffic gives a restarted AP an opportunity to reject a stale
// association even when the radio missed its brief beacon interruption.
static const uint32_t kIdleAnnouncementIntervalMs = 10000;
static uint32_t idle_announcement_since_ms;
static uint32_t rng;
static bool initialized;
static bool active;
static bool mdns_initialized;
static bool mdns_registered;
static FTP_WORK NetMdnsResult mdns_result;

// lwIP may still be walking the host/service while invoking its callback.
// Record conflicts here and release the registration after input/timers return.
static void mdns_name_result(struct netif *netif, u8_t state, s8_t slot) {
  (void)slot;
  if (netif == &interface && mdns_registered) {
    mdns_result.state =
        state == MDNS_PROBING_SUCCESSFUL ? NET_MDNS_READY : NET_MDNS_CONFLICT;
  }
}

static void mdns_unregister(void) {
  if (mdns_registered) {
    mdns_resp_remove_netif(&interface);
    mdns_registered = false;
  }
}

void net_ip_mdns_stop(void) {
  mdns_unregister();
  mdns_result.state = NET_MDNS_OFF;
}

static void mdns_service_text(struct mdns_service *service, void *context) {
  (void)context;
  // A virtual FTP path, never the private physical export root or credentials.
  // lwIP clears the TXT scratch buffer before this fixed six-byte item.
  if (mdns_resp_add_service_txtitem(service, "path=/", 6) != ERR_OK) {
    mdns_result.state = NET_MDNS_FAILED;
  }
}

void net_ip_mdns_start(const char *hostname, uint16_t port) {
  net_ip_mdns_stop();
  memset(&mdns_result, 0, sizeof(mdns_result));
  if (!hostname || !*hostname) {
    return;
  }
  mdns_result.state = NET_MDNS_FAILED;
  if (!active || !result.ready || !port || !ftp_hostname(hostname)) {
    return;
  }
  strcpy(mdns_result.hostname, hostname);
  mdns_result.port = port;
  if (!mdns_initialized) {
    // The reserved PCB/client-data slot are initialized once, never once per
    // reconnect. All per-interface allocations and timers are released below.
    mdns_resp_init();
    mdns_resp_register_name_result_cb(mdns_name_result);
    mdns_initialized = true;
  }
  if (mdns_resp_add_netif(&interface, hostname) != ERR_OK) {
    return;
  }
  mdns_registered = true;
  if (mdns_resp_add_service(&interface,
                            hostname,
                            "_ftp",
                            DNSSD_PROTO_TCP,
                            port,
                            mdns_service_text,
                            NULL) < 0) {
    mdns_unregister();
    return;
  }
  mdns_result.state = NET_MDNS_PROBING;
}

const NetMdnsResult *net_ip_mdns_result(void) {
  return &mdns_result;
}

static void mdns_finish_callbacks(void) {
  if (mdns_result.state == NET_MDNS_CONFLICT ||
      mdns_result.state == NET_MDNS_FAILED) {
    mdns_unregister();
  }
}

bool net_ip_seed_from_entropy(const uint8_t entropy[32], uint32_t *seed) {
  if (!seed) {
    return false;
  }
  *seed = 0;
  if (!entropy) {
    return false;
  }
  // lwIP's xorshift is observable through DHCP XIDs. Give it a separate
  // one-way derivative, never bytes from the private supplicant DRBG input.
  static const uint8_t domain[] = "firmftp lwip rand v1";
  uint8_t digest[20];
  bool ok = wifi_hmac_sha1(entropy, 32, domain, sizeof(domain) - 1, digest);
  if (ok) {
    *seed = (uint32_t)digest[0] | (uint32_t)digest[1] << 8 |
            (uint32_t)digest[2] << 16 | (uint32_t)digest[3] << 24;
    if (!*seed) {
      *seed = 1;  // xorshift's all-zero state is absorbing.
    }
  }
  wifi_secret_clear(digest, sizeof(digest));
  return ok;
}

u32_t sys_now(void) {
  return milliseconds;
}

uint32_t net_ip_random(void) {
  // A one-way derivative of device entropy supplies the seed. DHCP XID/ACD uses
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
  bool was_ready = result.ready;
  if (result.ready && (!netif_is_up(n) || !netif_is_link_up(n) ||
                       memcmp(result.lease, &ip->addr, 4))) {
    ftp_server_stop();
    net_ip_mdns_stop();
    net_time_cancel();
  }
  unsigned first = ip4_addr1(ip);
  result.ready = active && netif_is_up(n) && netif_is_link_up(n) &&
                 (result.static_address || dhcp_supplied_address(n)) &&
                 !result.address_conflict && first > 0 && first != 127 &&
                 first < 224 && !ip4_addr_isbroadcast(ip, n);
  if (result.ready) {
    if (!was_ready || memcmp(result.lease, &ip->addr, 4)) {
      idle_announcement_since_ms = milliseconds;
    }
    result.lease_obtained = true;
    memcpy(result.lease, &netif_ip4_addr(n)->addr, 4);
  }
}

static void static_address_checked(struct netif *netif,
                                   acd_callback_enum_t state) {
  if (!active) {
    return;
  }
  if (state == ACD_IP_OK && !result.address_conflict) {
    ip4_addr_t address, netmask, gateway;
    memcpy(&address.addr, configuration.address, 4);
    memcpy(&netmask.addr, configuration.netmask, 4);
    memcpy(&gateway.addr, configuration.gateway, 4);
    netif_set_addr(netif, &address, &netmask, &gateway);
  } else if (state == ACD_DECLINE) {
    // Do not pick another address or fall back to DHCP. The session owner
    // drains storage and retries the configured address through normal
    // recovery.
    result.address_conflict = true;
    netif_set_addr(netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
  }
  changed(netif);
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
  n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET |
             NETIF_FLAG_IGMP;
  n->output = etharp_output;
  n->linkoutput = output;
  return ERR_OK;
}

bool net_ip_start(const uint8_t mac[6],
                  uint32_t seed,
                  uint32_t now_ms,
                  const NetIpConfig *config) {
  if (!mac || active || (mac[0] & 1) ||
      (config && !net_ip_config_valid(config))) {
    return false;
  }
  milliseconds = now_ms;
  idle_announcement_since_ms = now_ms;
  rng = seed ? seed : 1;
  if (!initialized) {
    lwip_init();
    initialized = true;
  } else {
    sys_restart_timeouts(); /* Port was stopped; resume cyclic timers at this
                               clock epoch. */
  }
  // DHCP replaces these with supplied resolvers. Static/no-DNS networks use
  // public recursive DNS; never mistake a gateway for a DNS service.
  ip_addr_t resolver;
  IP_ADDR4(&resolver, 1, 1, 1, 1);
  dns_setserver(0, &resolver);
  IP_ADDR4(&resolver, 1, 0, 0, 1);
  dns_setserver(1, &resolver);
  configuration = config ? *config : (NetIpConfig){0};
  memset(&result, 0, sizeof(result));
  result.static_address = configuration.manual;
  memset(&static_acd, 0, sizeof(static_acd));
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
  if (!configuration.manual) {
    dhcp_set_struct(&interface, &client);
  }
  netif_set_default(&interface);
  active = true;
  result.started = true;
  netif_set_up(&interface);
  netif_set_link_up(&interface);
  err_t error;
  if (configuration.manual) {
    ip4_addr_t address;
    memcpy(&address.addr, configuration.address, 4);
    acd_add(&interface, &static_acd, static_address_checked);
    error = acd_start(&interface, &static_acd, address);
  } else {
    error = dhcp_start(&interface);
  }
  if (error != ERR_OK) {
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
    mdns_finish_callbacks();
    changed(&interface);
    // Do not compete with queued application traffic or send an address before
    // DHCP/ACD accepts it. This is an announcement, not a reachability timeout:
    // no reply is required, and failure never revokes IP readiness. The normal
    // queue/credit/key barriers still control submission to the radio.
    if (result.ready && !count &&
        (uint32_t)(milliseconds - idle_announcement_since_ms) >=
            kIdleAnnouncementIntervalMs) {
      // Rate-limit allocation failure too; never retry on every service tick.
      idle_announcement_since_ms = milliseconds;
      if (etharp_gratuitous(&interface) == ERR_OK) {
        ++result.idle_announcements_queued;
      } else {
        ++result.idle_announcements_failed;
      }
    }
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
  mdns_finish_callbacks();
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
  idle_announcement_since_ms = milliseconds;
  result.tx_bytes += lengths[head];
  memset(tx[head], 0, lengths[head]);
  lengths[head] = 0;
  head = (head + 1) % NET_IP_TX_SLOTS;
  --count;
  result.tx_depth = (uint8_t)count;
}

void net_ip_stop(void) {
  net_time_cancel();
  ftp_server_stop();
  net_ip_mdns_stop();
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
  if (configuration.manual) {
    acd_stop(&static_acd);
    acd_remove(&interface, &static_acd);
  } else {
    dhcp_release_and_stop(&interface);
  }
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
