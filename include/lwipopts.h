/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#define NO_SYS 1
#define SYS_LIGHTWEIGHT_PROT 0
#define LWIP_SOCKET 0
#define LWIP_NETCONN 0
#define LWIP_DONT_PROVIDE_BYTEORDER_FUNCTIONS
#define LWIP_IPV4 1
#define LWIP_IPV6 0
#define LWIP_ARP 1
#define LWIP_ETHERNET 1
#define LWIP_ICMP 1
#define LWIP_UDP 1
#define LWIP_TCP 1
// Only FTP passive data listeners opt in, after checking live bindings.
#define SO_REUSE 1
#define TCP_MSS 1024
#define TCP_WND 4096
#define TCP_SND_BUF 8192
#define TCP_SND_QUEUELEN 32
#define TCP_QUEUE_OOSEQ 0
#define MEMP_NUM_TCP_PCB 72
#define MEMP_NUM_TCP_PCB_LISTEN 33
#define MEMP_NUM_TCP_SEG 512
#define LWIP_HOOK_FILENAME "net_lwip_hooks.h"
#define LWIP_HOOK_TCP_ISN net_tcp_isn
#define LWIP_RAW 0
#define LWIP_DHCP 1
#define LWIP_DHCP_DOES_ACD_CHECK 1
#define LWIP_ACD 1
#define LWIP_AUTOIP 0
#define LWIP_DNS 1
#define DNS_TABLE_SIZE 3
#define DNS_MAX_SERVERS 2
#define DNS_MAX_SOURCE_PORTS 2
#define LWIP_IGMP 1
#define LWIP_MDNS_RESPONDER 1
#define LWIP_MDNS_SEARCH 0
#define MDNS_MAX_SERVICES 1
#define MDNS_MAX_STORED_PKTS 4
#define LWIP_NUM_NETIF_CLIENT_DATA 1
#define MDNS_RESP_USENETIF_EXTCALLBACK 0
#define IP_REASSEMBLY 0
#define IP_FRAG 0
#define IP_FORWARD 0
#define LWIP_NETIF_HOSTNAME 0
#define LWIP_NETIF_STATUS_CALLBACK 1
#define LWIP_NETIF_LINK_CALLBACK 1
#define MEM_ALIGNMENT 8
#define MEM_SIZE (512 * 1024)
#define MEM_LIBC_MALLOC 0
#define MEMP_MEM_MALLOC 0
#define MEMP_NUM_PBUF 8
#define MEMP_NUM_UDP_PCB 7
// Cyclic timers plus probe/announce, five IPv4 response timers, and four
// retained truncated questions. Keep headroom for TCP/ACD scheduling.
#define MEMP_NUM_SYS_TIMEOUT 24
#define PBUF_POOL_SIZE 32
#define PBUF_POOL_BUFSIZE 1536
#define ARP_TABLE_SIZE 8
#define ARP_QUEUEING 0
#define LWIP_STATS 1
#define LWIP_STATS_DISPLAY 0
#define MEM_STATS 1
#define MEMP_STATS 1

// Manual SNTP owns DNS separately so cancelled lookups cannot restart SNTP.
#include "net_time.h"
#define SNTP_MAX_SERVERS 1
#define SNTP_SERVER_DNS 0
#define SNTP_CHECK_RESPONSE 2
#define SNTP_STARTUP_DELAY 0
#define SNTP_RECV_TIMEOUT 60000
#define SNTP_SET_SYSTEM_TIME_NTP(s, f) net_time_received((s), (f))
#define SNTP_GET_SYSTEM_TIME_NTP(s, f) net_time_nonce(&(s), &(f))
#define SNTP_VALIDATE_RESPONSE(p) net_time_validate(p)
