/* SPDX-License-Identifier: GPL-3.0-only */
#include "net_time.h"
#include "net_ip.h"
#include "ip_fixtures.h"
#include "lwip/dns.h"
#include "lwip/apps/sntp.h"
#include "lwip/udp.h"
#include "lwip/stats.h"
#include <assert.h>
#include <stdio.h>

static const uint8_t mac[6] = {2, 1, 2, 3, 4, 5};
static uint32_t now;
static uint8_t query[512], request[48];
static size_t query_size;
static unsigned dns_port, ntp_port, requests;

static unsigned read16(const uint8_t *p) {
  return (unsigned)p[0] << 8 | p[1];
}
static void put32(uint8_t *p, uint32_t n) {
  p[0] = n >> 24;
  p[1] = n >> 16;
  p[2] = n >> 8;
  p[3] = n;
}
static void drain(void) {
  size_t size;
  const uint8_t *frame;
  while ((frame = net_ip_tx_peek(&size))) {
    if (size >= 42 && frame[12] == 8 && !frame[13] && frame[23] == 17) {
      unsigned port = read16(frame + 36);
      if (port == 53) {
        query_size = size - 42;
        assert(query_size <= sizeof(query));
        memcpy(query, frame + 42, query_size);
        dns_port = read16(frame + 34);
      } else if (port == 123) {
        assert(size == 90);
        memcpy(request, frame + 42, 48);
        ntp_port = read16(frame + 34);
        ++requests;
      }
    }
    bool arp_request = size >= 42 && frame[12] == 8 && frame[13] == 6 &&
                       frame[21] == 1 && !memcmp(frame + 38, ipt_server, 4);
    net_ip_tx_submitted();
    if (arp_request) {
      uint8_t arp[60];
      net_ip_input(arp, ipt_arp(arp, mac, false));
    }
  }
}
static void advance(unsigned ms) {
  while (ms) {
    unsigned step = ms > 1000 ? 1000 : ms;
    now += step;
    ms -= step;
    net_time_poll(now);
    net_ip_tick(now);
    drain();
  }
}

static void input(const uint8_t *data,
                  size_t size,
                  unsigned from,
                  unsigned to,
                  bool wrong_ip) {
  uint8_t frame[700] = {0};
  assert(size + 42 <= sizeof(frame));
  memcpy(frame, mac, 6);
  memcpy(frame + 6, ipt_server_mac, 6);
  frame[12] = 8;
  uint8_t *ip = frame + 14, *udp = frame + 34;
  ip[0] = 0x45;
  ip[8] = 64;
  ip[9] = 17;
  memcpy(ip + 12, ipt_server, 4);
  memcpy(ip + 16, ipt_lease, 4);
  if (wrong_ip) {
    ip[15] = 2;
  }
  ipt_be16(ip + 2, size + 28);
  ipt_be16(ip + 10, ipt_sum(ip, 20));
  ipt_be16(udp, from);
  ipt_be16(udp + 2, to);
  ipt_be16(udp + 4, size + 8);
  memcpy(frame + 42, data, size);
  net_ip_input(frame, size + 42);
  drain();
}
static NetTimeSource asked = NET_TIME_CLOUDFLARE;
static void dns_answer(void) {
  uint8_t answer[600];
  for (unsigned i = 0; !query_size && i < 50; ++i) {
    advance(100);
  }
  // Verify the actual wire query names the chosen service: its host as
  // length-prefixed labels, then type A, class IN.
  uint8_t question[64];
  size_t length = 0;
  const char *host = net_time_source_host(asked);
  while (*host) {
    size_t label = strcspn(host, ".");
    question[length++] = (uint8_t)label;
    memcpy(question + length, host, label);
    length += label;
    host += label + (host[label] == '.');
  }
  static const uint8_t tail[] = {0, 0, 1, 0, 1};
  memcpy(question + length, tail, sizeof(tail));
  length += sizeof(tail);
  assert(query_size == 12 + length);
  assert(!memcmp(query + 12, question, length));
  memcpy(answer, query, query_size);
  answer[2] = 0x81;
  answer[3] = 0x80;
  answer[7] = 1;
  uint8_t record[] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 192, 0, 2, 1};
  memcpy(answer + query_size, record, sizeof(record));
  input(answer, query_size + sizeof(record), 53, dns_port, false);
}
static void reply(uint8_t out[48], int64_t utc) {
  memset(out, 0, 48);
  out[0] = 0x24;
  out[1] = 2;
  memcpy(out + 24, request + 40, 8);
  put32(out + 32, (uint32_t)(utc + 2208988800ll));
  put32(out + 40, (uint32_t)(utc + 2208988800ll));
}
static void start(void) {
  NetIpConfig config = {.manual = true,
                        .address = {192, 0, 2, 42},
                        .netmask = {255, 255, 255, 0}};
  assert(net_ip_start(mac, 1234, now, &config));
  for (unsigned i = 0; i < 100 && !net_ip_result()->ready; ++i) {
    advance(100);
  }
  assert(net_ip_result()->ready);
  ip_addr_t resolver;
  IP_ADDR4(&resolver, 192, 0, 2, 1);
  dns_setserver(0, &resolver);
  uint8_t arp[60];
  net_ip_input(arp, ipt_arp(arp, mac, false));
  drain();
}
static uint32_t began;  // When the latest request started.
static void begin(void) {
  advance(60000);
  query_size = 0;
  began = now;
  assert(net_time_start(now, asked));
  assert(net_time_result()->source == asked);
  drain();
  if (net_time_result()->state == NET_TIME_RESOLVING) {
    dns_answer();
  }
  assert(net_time_result()->state == NET_TIME_WAITING);
  // One request at a time, whichever service is asked.
  assert(!net_time_start(now, NET_TIME_CLOUDFLARE));
  assert(!net_time_start(now, NET_TIME_POOL));
}
int main(void) {
  assert(!strcmp(net_time_source_name(NET_TIME_CLOUDFLARE), "Cloudflare"));
  assert(!strcmp(net_time_source_host(NET_TIME_CLOUDFLARE),
                 "time.cloudflare.com"));
  assert(!strcmp(net_time_source_name(NET_TIME_POOL), "NTP Pool"));
  // The project's registered vendor zone, never the general pool names.
  assert(!strcmp(net_time_source_host(NET_TIME_POOL), "firmftp.pool.ntp.org"));
  assert(!net_time_source_name(NET_TIME_SOURCES) &&
         !net_time_source_host(NET_TIME_SOURCES));
  assert(!net_time_start(0, NET_TIME_CLOUDFLARE));
  start();
  assert(!net_time_start(now, NET_TIME_SOURCES));
  assert(!net_time_available(now, NET_TIME_SOURCES));
  begin();
  unsigned sent = requests;
  uint8_t good[48], bad[48];
  reply(good, 2208988800ll);  // 2040: NTP era 1, independent of unset RTC.
  for (unsigned i = 0; i < 7; ++i) {
    memcpy(bad, good, sizeof(bad));
    switch (i) {
      case 0:
        bad[0] |= 0xc0;
        break;  // unsynchronized
      case 1:
        bad[0] = 0x0c;
        break;  // unsupported version
      case 2:
        bad[1] = 16;
        break;
      case 3:
        bad[24] ^= 1;
        break;  // stale/unrelated transaction
      case 4:
        memset(bad + 40, 0, 8);
        break;
      case 5:
        bad[0] = 0x23;
        break;  // client, not server
      case 6:
        bad[8] = 0x7f;
        break;  // expired dispersion
    }
    input(bad, 48, 123, ntp_port, false);
    assert(net_time_result()->state == NET_TIME_WAITING);
  }
  input(good, 47, 123, ntp_port, false);
  input(good, 48, 124, ntp_port, false);
  input(good, 48, 123, ntp_port, true);
  assert(net_time_result()->state == NET_TIME_WAITING);
  input(good, 48, 123, ntp_port, false);
  assert(net_time_result()->state == NET_TIME_RECEIVED);
  advance(1);
  int64_t utc;
  assert(!sntp_enabled());
  assert(net_time_take(&utc) && utc == 2208988800ll);
  net_time_applied(true);
  assert(!net_time_take(&utc) && !net_time_available(now, asked));
  advance(began + 59999 - now);
  assert(requests == sent);  // Upstream periodic poll was removed.
  // A request pauses both services for the same minute.
  assert(!net_time_available(now, NET_TIME_CLOUDFLARE) &&
         !net_time_available(now, NET_TIME_POOL));
  advance(1);
  assert(net_time_available(now, NET_TIME_CLOUDFLARE) &&
         net_time_available(now, NET_TIME_POOL));

  // The other service resolves its own name and reaches the same result.
  asked = NET_TIME_POOL;
  begin();
  reply(good, 1760000000);
  input(good, 48, 123, ntp_port, false);
  advance(1);
  assert(net_time_take(&utc) && utc == 1760000000);
  assert(net_time_result()->source == NET_TIME_POOL);
  net_time_applied(true);

  begin();
  reply(good, 1760000000);
  good[1] = 0;
  good[24] ^= 1;
  input(good, 48, 123, ntp_port, false);
  assert(net_time_result()->state == NET_TIME_WAITING);
  good[24] ^= 1;
  input(good, 48, 123, ntp_port, false);
  advance(1);
  assert(net_time_result()->state == NET_TIME_FAILED);
  advance(60000);
  // A kiss of death pauses the service that sent it for an hour. The other
  // one is usable again after the ordinary minute.
  assert(!net_time_available(now, NET_TIME_POOL));
  assert(net_time_available(now, NET_TIME_CLOUDFLARE));
  assert(!net_time_start(now, NET_TIME_POOL));
  advance(began + 3599999 - now);
  assert(!net_time_available(now, NET_TIME_POOL));
  advance(1);
  assert(net_time_available(now, NET_TIME_POOL));
  asked = NET_TIME_CLOUDFLARE;

  // RTC failure is explicit, does not trigger another network request.
  begin();
  reply(good, 1760000000);
  input(good, 48, 123, ntp_port, false);
  advance(1);
  assert(net_time_take(&utc));
  net_time_applied(false);
  assert(net_time_result()->state == NET_TIME_CLOCK_FAILED);

  begin();
  advance(20000);
  assert(net_time_result()->state == NET_TIME_FAILED && !net_time_take(&utc));

  // Cancel a DNS lookup, then deliver its otherwise valid answer.
  advance(60000);
  query_size = 0;
  assert(net_time_start(now, asked));
  drain();
  assert(net_time_result()->state == NET_TIME_RESOLVING);
  sent = requests;
  net_time_cancel();
  dns_answer();
  assert(requests == sent && net_time_result()->state == NET_TIME_CANCELLED);

  // Allocation pressure must fail without asserting or writing the clock.
  advance(60000);
  query_size = 0;
  assert(net_time_start(now, asked));
  drain();
  assert(net_time_result()->state == NET_TIME_RESOLVING);
  struct udp_pcb *occupied[8];
  unsigned count = 0;
  while (count < 8 && (occupied[count] = udp_new()) != NULL) {
    ++count;
  }
  assert(count > 0 && count < 8);
  dns_answer();
  assert(net_time_result()->state == NET_TIME_FAILED && !sntp_enabled());
  for (unsigned i = 0; i < count; ++i) {
    udp_remove(occupied[i]);
  }

  // Received-but-unapplied results cannot survive a link loss.
  begin();
  reply(good, 1760000000);
  input(good, 48, 123, ntp_port, false);
  net_ip_stop();
  assert(!net_time_take(&utc));
  assert(net_time_result()->state == NET_TIME_CANCELLED);
  start();

  // Deadline/cooldown arithmetic remains correct across monotonic wrap.
  now = 0xfffff000;
  begin();
  advance(20000);
  assert(net_time_result()->state == NET_TIME_FAILED);
  assert(!net_time_available(now, asked));
  advance(60000);
  assert(net_time_available(now, asked));
  net_ip_stop();
  puts(
      "NTP: actual DNS/UDP/SNTP, malformed/stale replies, 2036 era, KoD, "
      "one-shot cleanup, cancellation and wrap PASS");
}
