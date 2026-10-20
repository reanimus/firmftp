/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "tcp_diag.h"
#include "net_ip.h"
#include "net_lwip_hooks.h"
#include "ip_fixtures.h"
#include "lwip/tcp.h"
#include "lwip/prot/tcp.h"
#include <assert.h>
#include <stdio.h>

static const uint8_t mac[6] = {2, 1, 2, 3, 4, 5};
static uint32_t now;
static uint32_t client_seq;
static uint32_t server_seq;
static uint8_t received_bytes[16384];
static size_t received_size;
static bool server_fin;
static unsigned port = 50004;
static unsigned window = 8192;
static uint32_t be32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
         p[3];
}

static void putbe(uint8_t *p, uint32_t v) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(v >> (24 - i * 8));
  }
}

static void putle(uint8_t *p, uint32_t v) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(v >> (i * 8));
  }
}

static uint16_t checksum(const uint8_t *ip, size_t n) {
  uint8_t buf[1600] = {0};
  assert(n + 12 <= sizeof(buf));
  memcpy(buf, ip + 12, 8);
  buf[9] = 6;
  ipt_be16(buf + 10, (unsigned)n);
  memcpy(buf + 12, ip + 20, n);
  return ipt_sum(buf, n + 12);
}

static void send_packet(unsigned flags, const uint8_t *body, size_t n) {
  uint8_t frame[1506] = {0};
  assert(n <= 1400);
  memcpy(frame, mac, 6);
  memcpy(frame + 6, ipt_server_mac, 6);
  frame[12] = 8;
  uint8_t *ip = frame + 14, *tcp = ip + 20;
  ip[0] = 0x45;
  ip[8] = 64;
  ip[9] = 6;
  ipt_be16(ip + 2, (unsigned)n + 40);
  memcpy(ip + 12, ipt_server, 4);
  memcpy(ip + 16, ipt_lease, 4);
  ipt_be16(ip + 10, ipt_sum(ip, 20));
  ipt_be16(tcp, port);
  ipt_be16(tcp + 2, TCP_DIAG_PORT);
  putbe(tcp + 4, client_seq);
  putbe(tcp + 8, server_seq);
  tcp[12] = 0x50;
  tcp[13] = (uint8_t)flags;
  ipt_be16(tcp + 14, window);
  if (n) {
    memcpy(tcp + 20, body, n);
  }
  ipt_be16(tcp + 16, checksum(ip, n + 20));
  net_ip_input(frame, n + 54);
  client_seq += (uint32_t)n + !!(flags & TCP_SYN) + !!(flags & TCP_FIN);
}

static void drain(bool ack) {
  size_t n;
  const uint8_t *p;
  unsigned count = 0;
  while ((p = net_ip_tx_peek(&n))) {
    assert(++count < 100);
    uint8_t copy[1506];
    memcpy(copy, p, n);
    net_ip_tx_submitted();
    p = copy;
    if (n < 54 || p[12] != 8 || p[13] != 0 || p[23] != 6) {
      continue;
    }
    assert(p[14] == 0x45 && !ipt_sum(p + 14, 20));
    unsigned size = ((unsigned)p[16] << 8) | p[17];
    assert(size + 14 <= n && size >= 40);
    const uint8_t *tcp = p + 34;
    unsigned head = (tcp[12] >> 4) * 4, flags = tcp[13];
    assert(head >= 20 && head <= size - 20 && !checksum(p + 14, size - 20));
    size_t bytes = size - 20 - head;
    uint32_t seq = be32(tcp + 4);
    if (flags & TCP_RST) {
      continue;
    }
    if (flags & TCP_SYN) {
      server_seq = seq + 1;
    } else if (bytes && seq == server_seq) {
      assert(received_size + bytes <= sizeof(received_bytes));
      memcpy(received_bytes + received_size, tcp + head, bytes);
      received_size += bytes;
      server_seq += (uint32_t)bytes;
    }
    if (flags & TCP_FIN) {
      server_fin = true;
      ++server_seq;
    }
    if (ack && (bytes || (flags & (TCP_SYN | TCP_FIN)))) {
      send_packet(TCP_ACK, NULL, 0);
    }
  }
}

static void tick(unsigned step) {
  now += step;
  net_ip_tick(now);
  tcp_diag_tick(now);
}

static void stop(void) {
  net_ip_stop();
  const NetIpResult *r = net_ip_result();
  assert(!r->mem_used && !r->pbuf_used && !r->udp_used && !r->tcp_used &&
         !r->tcp_listen_used && !r->tcp_seg_used && !r->tx_depth);
  assert(tcp_diag_result()->secret_cleared && !tcp_diag_result()->pending);
}

static void start(bool connect) {
  uint8_t pmk[32] = {1}, nonce[32] = {2};
  ++port;
  window = 8192;
  assert(net_tcp_seed(pmk, nonce));
  assert(net_ip_start(mac, 1234, now, NULL));
  size_t n;
  const uint8_t *p = net_ip_tx_peek(&n);
  assert(p && ipt_dhcp_type(p, n) == 1);
  uint8_t xid[4], reply[600];
  memcpy(xid, p + 46, 4);
  net_ip_tx_submitted();
  net_ip_input(reply, ipt_reply(reply, mac, xid, 2));
  drain(false);
  net_ip_input(reply, ipt_reply(reply, mac, xid, 5));
  for (unsigned i = 0; i < 750 && !net_ip_result()->ready; ++i) {
    now += 20;
    net_ip_tick(now);
    drain(false);
  }
  assert(net_ip_result()->ready);
  uint8_t arp[60];
  net_ip_input(arp, ipt_arp(arp, mac, false));
  drain(false);
  assert(tcp_diag_start(now));
  assert(!tcp_diag_start(now));
  received_size = 0;
  server_fin = false;
  client_seq = 1000;
  server_seq = 0;
  if (connect) {
    send_packet(TCP_SYN, NULL, 0);
    drain(true);
    assert(tcp_diag_result()->accepted);
    tick(1);
    drain(true);
    assert(received_size == 16 && !memcmp(received_bytes, "FFM3RDY1", 8));
    assert(tcp_diag_result()->queued == 16 && tcp_diag_result()->acked == 16);
    received_size = 0;
  }
}

static void data(const uint8_t *p, size_t n, unsigned chunk) {
  while (n) {
    size_t take = n > chunk ? chunk : n;
    send_packet(TCP_ACK | TCP_PSH, p, take);
    p += take;
    n -= take;
    tick(1);
    drain(true);
    assert(!tcp_diag_result()->error);
  }
  for (unsigned i = 0; i < 8; ++i) {
    tick(1);
    drain(true);
  }
}

static void block(unsigned seq,
                  unsigned size,
                  struct tc_sha256_state_struct *total) {
  uint8_t buf[4144];
  memcpy(buf, "FFM3BLK1", 8);
  putle(buf + 8, seq);
  putle(buf + 12, size);
  for (unsigned i = 0; i < size; ++i) {
    buf[48 + i] = test_stream_pattern(seq, i);
  }
  struct tc_sha256_state_struct h;
  tc_sha256_init(&h);
  tc_sha256_update(&h, buf + 48, size);
  tc_sha256_final(buf + 16, &h);
  tc_sha256_update(total, buf + 48, size);
  received_size = 0;
  data(buf, 48 + size, seq & 1 ? 431 : 899);
  assert(received_size == 48 + size && !memcmp(received_bytes, "FFM3ACK1", 8) &&
         !memcmp(received_bytes + 8, buf + 8, 40 + size));
  assert(tcp_diag_result()->queued == tcp_diag_result()->acked &&
         !tcp_diag_result()->pending);
}

static void success(void) {
  start(true);
  uint32_t t = now;
  struct tc_sha256_state_struct total;
  tc_sha256_init(&total);
  unsigned bytes = 0;
  for (unsigned i = 0; i < 32; ++i) {
    unsigned size = i % 3 == 0 ? 1 : (i % 3 == 1 ? 4096 : 513);
    block(i, size, &total);
    bytes += size;
    if (i < 31) {
      tick(20000);
      drain(true);
      assert(!tcp_diag_result()->error);
    }
  }
  assert(now - t > 600000);
  uint8_t final[48];
  memcpy(final, "FFM3END1", 8);
  putle(final + 8, 32);
  putle(final + 12, bytes);
  tc_sha256_final(final + 16, &total);
  received_size = 0;
  data(final, 48, 7);
  assert(received_size == 48 && !memcmp(received_bytes, "FFM3DONE", 8) &&
         !memcmp(received_bytes + 8, final + 8, 40));
  assert(!tcp_diag_result()->done && tcp_diag_result()->stream.done);
  send_packet(TCP_ACK | TCP_FIN, NULL, 0);
  tick(1);
  drain(true);
  tick(1);
  assert(server_fin && tcp_diag_result()->done && !tcp_diag_result()->error);
  assert(tcp_diag_result()->stream.bytes == bytes &&
         tcp_diag_result()->stream.elapsed_ms >= 600000);
  stop();
}

static void failures(void) {
  start(false);
  tick(TCP_DIAG_WAIT_MS);
  assert(tcp_diag_result()->error == TCP_DIAG_CLIENT_TIMEOUT);
  stop();
  start(true);
  tick(TCP_DIAG_IDLE_MS);
  assert(tcp_diag_result()->error == TCP_DIAG_IDLE);
  stop();
  start(true);
  send_packet(TCP_ACK | TCP_FIN, NULL, 0);
  tick(1);
  assert(tcp_diag_result()->error == TCP_DIAG_EARLY_CLOSE);
  stop();
  start(true);
  send_packet(TCP_ACK | TCP_RST, NULL, 0);
  tick(1);
  assert(tcp_diag_result()->error == TCP_DIAG_CONNECTION);
  stop();
  start(true);
  uint8_t bad[48] = {0};
  send_packet(TCP_ACK, bad, 48);
  tick(1);
  assert(tcp_diag_result()->error == TCP_DIAG_PROTOCOL &&
         tcp_diag_result()->stream.error == TEST_STREAM_HEADER_ERROR);
  stop();
  // Stop owns both a retained application pbuf and lwIP-refused pbuf.
  start(true);
  uint8_t partial[20] = {0};
  memcpy(partial, "FFM3BLK1", 8);
  putle(partial + 12, 4096);
  send_packet(TCP_ACK, partial, 20);
  send_packet(TCP_ACK, partial, 20);
  assert(tcp_diag_result()->pending == 20 && tcp_diag_result()->refused);
  stop();
  // Link loss while SYN_RCVD: remove lwIP-owned half-open PCB too.
  start(false);
  send_packet(TCP_SYN, NULL, 0);
  drain(false);
  stop();
  start(true);
  tick(TCP_DIAG_SESSION_MS);
  assert(tcp_diag_result()->error == TCP_DIAG_DEADLINE);
  stop();
}

static void backpressure_busy(void) {
  start(true);
  uint32_t old_client = client_seq, old_server = server_seq;
  unsigned old_port = port;
  ++port;
  client_seq = 9000;
  server_seq = 0;
  send_packet(TCP_SYN, NULL, 0);
  drain(true);
  assert(tcp_diag_result()->busy == 1 && !tcp_diag_result()->error);
  port = old_port;
  client_seq = old_client;
  server_seq = old_server;
  window = 0;
  send_packet(TCP_ACK, NULL, 0);
  drain(false);
  uint8_t buf[4144];
  struct tc_sha256_state_struct hash;
  for (unsigned seq = 0; seq < 2; ++seq) {
    memcpy(buf, "FFM3BLK1", 8);
    putle(buf + 8, seq);
    putle(buf + 12, 4096);
    for (unsigned i = 0; i < 4096; ++i) {
      buf[48 + i] = test_stream_pattern(seq, i);
    }
    tc_sha256_init(&hash);
    tc_sha256_update(&hash, buf + 48, 4096);
    tc_sha256_final(buf + 16, &hash);
    for (size_t at = 0; at < sizeof(buf);) {
      size_t n = sizeof(buf) - at;
      if (n > 899) {
        n = 899;
      }
      send_packet(TCP_ACK, buf + at, n);
      at += n;
      tick(1);
      drain(false);
    }
  }
  const TcpDiagResult *r = tcp_diag_result();
  assert(!r->error && r->queued > r->acked && r->queued - r->acked <= 8192);
  assert(net_ip_result()->mem_used <
         32768); /* Fixed send heap, no lost stream buffer. */
  window = 8192;
  received_size = 0;
  send_packet(TCP_ACK, NULL, 0);
  drain(true);
  for (unsigned i = 0; i < 20; ++i) {
    tick(25);
    drain(true);
  }
  assert(!r->error && r->stream.blocks == 2 && r->queued == r->acked &&
         received_size == 2 * sizeof(buf));
  assert(!memcmp(received_bytes, "FFM3ACK1", 8) &&
         !memcmp(received_bytes + sizeof(buf), "FFM3ACK1", 8));
  stop();
}

static void isn(void) {
  uint8_t pmk[32] = {1}, nonce[32] = {2};
  uint32_t ip_seed;
  assert(net_ip_seed_from_entropy(nonce, &ip_seed));
  // Independent Python hmac/hashlib vector, separate from the ISN domain.
  assert(ip_seed == 0xfca0e735u);
  uint32_t same_seed;
  assert(net_ip_seed_from_entropy(nonce, &same_seed) && same_seed == ip_seed);
  nonce[31] = 1;
  assert(net_ip_seed_from_entropy(nonce, &same_seed) && same_seed != ip_seed);
  nonce[31] = 0;
  assert(!net_ip_seed_from_entropy(NULL, &same_seed) && !same_seed);
  assert(!net_ip_seed_from_entropy(nonce, NULL));
  ip_addr_t local, remote;
  IP_ADDR4(&local, 192, 0, 2, 42);
  IP_ADDR4(&remote, 192, 0, 2, 1);
  assert(net_tcp_seed(pmk, nonce));
  uint32_t a = net_tcp_isn(&local, 10, &remote, 20);
  assert(
      a ==
      0xf25609e9u); /* Independent Python hashlib/HMAC vector at sys_now=0. */
  assert(a == net_tcp_isn(&local, 10, &remote, 20));
  assert(a != net_tcp_isn(&local, 10, &remote, 21));
  nonce[1] = 1;
  assert(net_tcp_seed(pmk, nonce));
  assert(a != net_tcp_isn(&local, 10, &remote, 20));
  tcp_diag_stop();
  assert(!tcp_diag_start(now) && tcp_diag_result()->error == TCP_DIAG_CRYPTO);
}

int main(void) {
  isn();
  now = UINT32_MAX - 10000;
  success();
  failures();
  backpressure_busy();
  puts(
      "Actual lwIP TCP: SYN/ACK, fragmented checked stream, simulated >10min, "
      "FIN ACK, RST/timeouts, retained/refused pbuf and half-open cleanup "
      "passed");
}
