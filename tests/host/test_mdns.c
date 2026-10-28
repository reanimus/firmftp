/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "net_ip.h"
#include "ftp.h"
#include "ip_fixtures.h"
#include "lwip/netif.h"
#include "lwip/stats.h"
#include "lwip/mem.h"
#include "lwip/apps/mdns_priv.h"
#include <assert.h>
#include <stdio.h>

static const uint8_t mac[6] = {2, 1, 2, 3, 4, 5};
static uint32_t now;
static unsigned answers, services, names, pointers, texts;
static uint16_t expected_port = 2121;
static uint8_t expected_address[4];
static bool inspect_packets;

static unsigned read16(const uint8_t *p) {
  return (unsigned)p[0] << 8 | p[1];
}

// Decode real responder names, including compression, without using lwIP's
// decoder. A loop/invalid offset in a generated packet is a test failure.
static size_t name_read(const uint8_t *packet,
                        size_t size,
                        size_t offset,
                        char output[256]) {
  size_t resume = 0, used = 0;
  for (unsigned hops = 0; hops < 128; ++hops) {
    assert(offset < size);
    unsigned length = packet[offset++];
    if (!length) {
      output[used] = 0;
      return resume ? resume : offset;
    }
    if ((length & 0xc0) == 0xc0) {
      assert(offset < size);
      if (!resume) {
        resume = offset + 1;
      }
      offset = ((length & 63) << 8) | packet[offset];
      continue;
    }
    assert(length <= 63 && offset + length <= size && used + length + 1 < 256);
    if (used) {
      output[used++] = '.';
    }
    memcpy(output + used, packet + offset, length);
    offset += length;
    used += length;
  }
  assert(!"compression loop");
  return 0;
}

static void inspect(const uint8_t *frame, size_t size) {
  if (!inspect_packets || size < 54 || frame[12] != 8 || frame[13] ||
      frame[23] != 17 || read16(frame + 34) != 5353) {
    return;
  }
  assert(frame[22] == 255);
  const uint8_t *dns = frame + 42;
  size_t bytes = size - 42, offset = 12;
  if (!(dns[2] & 0x80)) {
    return;
  }
  ++answers;
  char name[256], target[256];
  for (unsigned i = 0; i < read16(dns + 4); ++i) {
    offset = name_read(dns, bytes, offset, name) + 4;
    assert(offset <= bytes);
  }
  unsigned records = read16(dns + 6) + read16(dns + 8) + read16(dns + 10);
  for (unsigned i = 0; i < records; ++i) {
    offset = name_read(dns, bytes, offset, name);
    assert(offset + 10 <= bytes);
    unsigned type = read16(dns + offset), length = read16(dns + offset + 8);
    offset += 10;
    assert(offset + length <= bytes);
    if (type == 1 && !strcmp(name, "test-3ds.local")) {
      assert(length == 4 && !memcmp(dns + offset, expected_address, 4));
      ++names;
    }
    if (type == 33 && !strcmp(name, "test-3ds._ftp._tcp.local")) {
      assert(length >= 7 && read16(dns + offset + 4) == expected_port);
      name_read(dns, bytes, offset + 6, target);
      assert(!strcmp(target, "test-3ds.local"));
      ++services;
    }
    if (type == 12 && !strcmp(name, "_ftp._tcp.local")) {
      name_read(dns, bytes, offset, target);
      assert(!strcmp(target, "test-3ds._ftp._tcp.local"));
      ++pointers;
    }
    if (type == 16 && !strcmp(name, "test-3ds._ftp._tcp.local")) {
      assert(length == 7 && dns[offset] == 6 &&
             !memcmp(dns + offset + 1, "path=/", 6));
      ++texts;
    }
    offset += length;
  }
}

static void drain(void) {
  size_t size;
  const uint8_t *frame;
  while ((frame = net_ip_tx_peek(&size))) {
    inspect(frame, size);
    net_ip_tx_submitted();
  }
}

static void advance(unsigned ms) {
  for (unsigned i = 0; i < ms; i += 25) {
    now += 25;
    net_ip_tick(now);
    drain();
  }
}

static void start(bool dhcp, unsigned last_octet) {
  NetIpConfig config = {.manual = !dhcp,
                        .address = {192, 0, 2, (uint8_t)last_octet},
                        .netmask = {255, 255, 255, 0}};
  if (dhcp) {
    memset(&config, 0, sizeof(config));
  }
  assert(net_ip_start(mac, 0x12345678, now, &config));
  uint8_t reply[600];
  for (unsigned tries = 0; tries < 1000 && !net_ip_result()->ready; ++tries) {
    size_t size;
    const uint8_t *frame;
    while ((frame = net_ip_tx_peek(&size))) {
      unsigned type = ipt_dhcp_type(frame, size);
      uint8_t xid[4] = {0};
      if (type) {
        memcpy(xid, frame + 46, 4);
      }
      net_ip_tx_submitted();
      if (type == 1 || type == 3) {
        size_t bytes = ipt_reply(reply, mac, xid, type == 1 ? 2 : 5);
        net_ip_input(reply, bytes);
      }
    }
    now += 25;
    net_ip_tick(now);
  }
  assert(net_ip_result()->ready);
  memcpy(expected_address, net_ip_result()->lease, 4);
  drain();
}

static size_t wire_name(uint8_t *out, const char *name) {
  size_t used = 0;
  while (*name) {
    const char *end = strchr(name, '.');
    size_t length = end ? (size_t)(end - name) : strlen(name);
    out[used++] = (uint8_t)length;
    memcpy(out + used, name, length);
    used += length;
    if (!end) {
      break;
    }
    name = end + 1;
  }
  out[used++] = 0;
  return used;
}

static void input_dns(const uint8_t *dns, size_t bytes) {
  uint8_t frame[600] = {1, 0, 0x5e, 0, 0, 0xfb};
  assert(bytes <= sizeof(frame) - 42);
  memcpy(frame + 6, ipt_server_mac, 6);
  frame[12] = 8;
  uint8_t *ip = frame + 14, *udp = frame + 34;
  ip[0] = 0x45;
  ip[8] = 255;
  ip[9] = 17;
  memcpy(ip + 12, ipt_server, 4);
  memcpy(ip + 16, (uint8_t[]){224, 0, 0, 251}, 4);
  ipt_be16(ip + 2, bytes + 28);
  ipt_be16(ip + 10, ipt_sum(ip, 20));
  ipt_be16(udp, 5353);
  ipt_be16(udp + 2, 5353);
  ipt_be16(udp + 4, bytes + 8);
  memcpy(frame + 42, dns, bytes);
  net_ip_input(frame, bytes + 42);
}

static void query(const char *name, unsigned type, bool truncated) {
  uint8_t dns[300] = {0};
  dns[2] = truncated ? 2 : 0;
  dns[5] = 1;
  size_t size = 12 + wire_name(dns + 12, name);
  ipt_be16(dns + size, type);
  ipt_be16(dns + size + 2, 1);
  input_dns(dns, size + 4);
}

static void conflict(void) {
  uint8_t dns[300] = {0};
  dns[2] = 0x84;
  dns[7] = 1;
  size_t size = 12 + wire_name(dns + 12, "test-3ds.local");
  ipt_be16(dns + size, 1);
  ipt_be16(dns + size + 2, 0x8001);
  dns[size + 7] = 120;
  ipt_be16(dns + size + 8, 4);
  memcpy(dns + size + 10, (uint8_t[]){192, 0, 2, 99}, 4);
  input_dns(dns, size + 14);
}

static void stop(void) {
  net_ip_stop();
  const NetIpResult *result = net_ip_result();
  assert(!result->mem_used && !result->pbuf_used && !result->tcp_used);
  // One global responder PCB is intentional; all per-netif state is gone.
  assert(result->udp_used == 1 && result->timeouts_used <= 8);
  assert(net_ip_mdns_result()->state == NET_MDNS_OFF);
}

int main(void) {
  now = UINT32_MAX - 18000;
  for (unsigned pass = 0; pass < 12; ++pass) {
    start(pass % 2, 42 + pass);
    unsigned baseline = net_ip_result()->timeouts_used;
    net_ip_mdns_start("", 2121);
    assert(net_ip_mdns_result()->state == NET_MDNS_OFF);
    expected_port = 2121 + pass;
    answers = names = services = pointers = texts = 0;
    inspect_packets = true;
    net_ip_mdns_start("test-3ds", expected_port);
    assert(net_ip_mdns_result()->state == NET_MDNS_PROBING);
    advance(3500);
    assert(net_ip_mdns_result()->state == NET_MDNS_READY);
    assert(answers && names && services && pointers && texts);
    answers = names = services = pointers = texts = 0;
    query("test-3ds.local", 1, false);
    advance(1500);
    assert(answers && names);
    query("_ftp._tcp.local", 12, false);
    advance(1500);
    assert(answers && names && services && pointers && texts);
    // Teardown with actual response/rate-limit timers and retained TC pbufs.
    query("_ftp._tcp.local", 12, true);
    assert(lwip_stats.memp[MEMP_PBUF_POOL]->used > 0);
    net_ip_mdns_stop();
    net_ip_tick(now);
    assert(!net_ip_result()->pbuf_used && !net_ip_result()->mem_used);
    assert(net_ip_result()->timeouts_used == baseline);
    answers = 0;
    advance(31000);
    query("test-3ds.local", 1, false);
    advance(1000);
    assert(!answers);
    net_ip_mdns_start("test-3ds", expected_port);
    // A competing host during probing disables discovery without taking FTP/IP
    // down.
    advance(300);
    conflict();
    assert(net_ip_mdns_result()->state == NET_MDNS_CONFLICT);
    assert(net_ip_result()->ready);
    stop();
    inspect_packets = false;
  }
  // The actual FTP listener owns discovery; an address change withdraws both.
  start(false, 42);
  FtpConfig ftp = {.port = 2345,
                   .first = 50010,
                   .last = 50020,
                   .sessions = 1,
                   .mdns_hostname = "test-3ds"};
  FtpIo storage = {0};
  assert(ftp_server_start(now, &ftp, &storage));
  assert(net_ip_mdns_result()->state == NET_MDNS_PROBING);
  assert(net_ip_mdns_result()->port == 2345);
  ip4_addr_t replacement;
  IP4_ADDR(&replacement, 192, 0, 2, 88);
  netif_set_ipaddr(netif_default, &replacement);
  assert(net_ip_mdns_result()->state == NET_MDNS_OFF);
  ftp_server_tick(now);
  assert(ftp_server_drained());
  stop();

  // Exhaust the real lwIP heap. Discovery failure must leave usable IP/FTP.
  start(false, 42);
  void *blocks[1024];
  size_t count = 0;
  while (count < 1024 && (blocks[count] = mem_malloc(512))) {
    ++count;
  }
  assert(count < 1024);
  net_ip_mdns_start("test-3ds", 2121);
  assert(net_ip_mdns_result()->state == NET_MDNS_FAILED);
  assert(net_ip_result()->ready);
  while (count) {
    mem_free(blocks[--count]);
  }
  stop();

  // Exercise the real parser with bounded malformed DNS datagrams under ASan.
  start(false, 42);
  net_ip_mdns_start("test-3ds", 2121);
  advance(2500);
  uint32_t random = 12345;
  for (unsigned i = 0; i < 20000; ++i) {
    uint8_t dns[280];
    for (size_t j = 0; j < sizeof(dns); ++j) {
      random = random * 1664525 + 1013904223;
      dns[j] = (uint8_t)(random >> 24);
    }
    input_dns(dns, i % sizeof(dns));
    advance(25);
  }
  stop();
  puts(
      "mDNS: multicast A/DNS-SD, configured port, DHCP/static reconnect, "
      "wraparound, conflicts, pending timers/TC cleanup and malformed input "
      "PASS");
  return 0;
}
