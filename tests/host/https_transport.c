/* SPDX-License-Identifier: GPL-3.0-only */
// Exercise the production HTTPS/TLS/HTTP state machine with a loopback TLS
// server. Only the raw TCP/DNS transport and trust-store boundary are shims;
// TLS certificate, hostname, time, encryption and HTTP checks are real.
#include "net_https.h"
#include "lwip/tcp.h"
#include "lwip/dns.h"
#include "lwip/netif.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netinet/in.h>

static struct netif network;
struct netif *netif_default = &network;
static struct tcp_pcb *connection;
static int socket_fd = -1;
static unsigned port;
static uint8_t pending_bytes[32768];
static size_t pending_size;
static char roots[16384];
static bool deferred_dns;
static dns_found_callback dns_callback;
static void *dns_context;
const char *update_ca_data(size_t *size) {
  *size = strlen(roots) + 1;
  return roots;
}
u8_t ip4_addr_isbroadcast_u32(u32_t address, const struct netif *netif) {
  (void)address;
  (void)netif;
  return 0;
}
err_t dns_gethostbyname(const char *name,
                        ip_addr_t *address,
                        dns_found_callback callback,
                        void *argument) {
  (void)name;
  if (deferred_dns) {
    dns_callback = callback;
    dns_context = argument;
    return ERR_INPROGRESS;
  }
  IP_ADDR4(address, 10, 1, 2, 3);
  return ERR_OK;
}
struct tcp_pcb *tcp_new_ip_type(u8_t type) {
  (void)type;
  assert(!connection);
  connection = calloc(1, sizeof(*connection));
  connection->snd_buf = 16384;
  return connection;
}
void tcp_arg(struct tcp_pcb *pcb, void *arg) {
  pcb->callback_arg = arg;
}
void tcp_recv(struct tcp_pcb *pcb, tcp_recv_fn fn) {
  pcb->recv = fn;
}
void tcp_err(struct tcp_pcb *pcb, tcp_err_fn fn) {
  pcb->errf = fn;
}
void tcp_recved(struct tcp_pcb *pcb, u16_t length) {
  (void)pcb;
  (void)length;
}
void tcp_abort(struct tcp_pcb *pcb) {
  assert(pcb == connection);
  if (socket_fd >= 0) {
    close(socket_fd);
  }
  socket_fd = -1;
  free(connection);
  connection = NULL;
  pending_size = 0;
}
err_t tcp_connect(struct tcp_pcb *pcb,
                  const ip_addr_t *address,
                  u16_t target,
                  tcp_connected_fn callback) {
  (void)address;
  assert(target == 443);
  socket_fd = socket(AF_INET, SOCK_STREAM, 0);
  assert(socket_fd >= 0);
  struct sockaddr_in remote = {0};
  remote.sin_family = AF_INET;
  remote.sin_port = htons(port);
  remote.sin_addr.s_addr = htonl(0x7f000001u);
  if (connect(socket_fd, (struct sockaddr *)&remote, sizeof(remote))) {
    return ERR_CONN;
  }
  assert(fcntl(socket_fd, F_SETFL, O_NONBLOCK) == 0);
  return callback(pcb->callback_arg, pcb, ERR_OK);
}
err_t tcp_write(struct tcp_pcb *pcb,
                const void *data,
                u16_t length,
                u8_t flags) {
  (void)pcb;
  assert(flags & TCP_WRITE_FLAG_COPY);
  if (length > sizeof(pending_bytes) - pending_size) {
    return ERR_MEM;
  }
  memcpy(pending_bytes + pending_size, data, length);
  pending_size += length;
  return ERR_OK;
}
err_t tcp_output(struct tcp_pcb *pcb) {
  (void)pcb;
  if (!pending_size) {
    return ERR_OK;
  }
  ssize_t sent = send(socket_fd, pending_bytes, pending_size, 0);
  if (sent > 0) {
    memmove(pending_bytes, pending_bytes + sent, pending_size - sent);
    pending_size -= sent;
    return ERR_OK;
  }
  return errno == EAGAIN || errno == EWOULDBLOCK ? ERR_OK : ERR_CONN;
}
u16_t pbuf_copy_partial(const struct pbuf *packet,
                        void *out,
                        u16_t length,
                        u16_t offset) {
  assert(offset + length <= packet->tot_len);
  memcpy(out, (uint8_t *)packet->payload + offset, length);
  return length;
}
u8_t pbuf_free(struct pbuf *packet) {
  free(packet->payload);
  free(packet);
  return 1;
}
static void input(void) {
  if (!connection) {
    return;
  }
  tcp_output(connection);
  uint8_t data[137];  // Deliberately fragment TLS records and HTTP headers.
  ssize_t count = recv(socket_fd, data, sizeof(data), 0);
  if (count < 0) {
    assert(errno == EAGAIN || errno == EWOULDBLOCK);
    return;
  }
  if (!count) {
    connection->recv(connection->callback_arg, connection, NULL, ERR_OK);
    return;
  }
  struct pbuf *packet = calloc(1, sizeof(*packet));
  packet->payload = malloc(count);
  memcpy(packet->payload, data, count);
  packet->len = packet->tot_len = count;
  assert(connection->recv(
             connection->callback_arg, connection, packet, ERR_OK) == ERR_OK);
}
static uint32_t milliseconds(void) {
  struct timespec now;
  assert(!clock_gettime(CLOCK_MONOTONIC, &now));
  return now.tv_sec * 1000u + now.tv_nsec / 1000000;
}
int main(int argc, char **argv) {
  // An optional fifth argument is the protocol and cipher suite the verified
  // connection must report, such as "TLSv1.3 TLS1-3-AES-128-GCM-SHA256".
  assert(argc == 5 || argc == 6);
  const char *expected_negotiation = argc == 6 ? argv[5] : NULL;
  port = strtoul(argv[1], NULL, 10);
  FILE *file = fopen(argv[2], "rb");
  assert(file);
  size_t bytes = fread(roots, 1, sizeof(roots) - 1, file);
  assert(!ferror(file) && feof(file));
  fclose(file);
  roots[bytes] = 0;
  int64_t utc = strtoll(argv[3], NULL, 10);
  bool large = !strcmp(argv[4], "large");
  // "progress" is "success" that also reports each increase in received body
  // bytes, so a test can time its server's next step against the download.
  bool progress = !strcmp(argv[4], "progress");
  bool expect_success = large || progress || !strcmp(argv[4], "success");
  size_t reported = 0;
  uint8_t output[8193];
  uint32_t now = milliseconds();
  // Retired DNS callbacks cannot create a socket or access a freed TLS owner.
  deferred_dns = true;
  assert(net_https_start(
      "https://github.com/test", output, sizeof(output), now, utc));
  net_https_cancel();
  ip_addr_t address;
  IP_ADDR4(&address, 10, 1, 2, 3);
  dns_callback("github.com", &address, dns_context);
  assert(!connection);
  deferred_dns = false;
  assert(net_https_start(
      "https://github.com/test", output, sizeof(output), now, utc));
  // Nothing is reported as negotiated before a handshake has been verified.
  assert(!net_https_negotiated()[0]);
  while (net_https_state() == HTTPS_RUNNING &&
         (uint32_t)(milliseconds() - now) < 15000) {
    input();
    net_https_poll(milliseconds(), utc);
    assert(net_https_received() <= sizeof(output));
    if (progress && net_https_received() > reported) {
      reported = net_https_received();
      printf("received %zu\n", reported);
      fflush(stdout);
    }
    struct timespec wait = {0, 1000000};
    nanosleep(&wait, NULL);
  }
  if (expect_success) {
    if (net_https_state() != HTTPS_DONE) {
      fprintf(stderr, "TLS failure: %s\n", net_https_error());
    }
    assert(net_https_state() == HTTPS_DONE);
    assert(net_https_received() == net_https_size());
    if (expected_negotiation &&
        strcmp(net_https_negotiated(), expected_negotiation)) {
      fprintf(stderr,
              "Negotiated %s, expected %s\n",
              net_https_negotiated(),
              expected_negotiation);
      return 1;
    }
    if (large) {
      assert(net_https_size() == sizeof(output));
      for (size_t i = 0; i < sizeof(output); ++i) {
        assert(output[i] == (uint8_t)(i % 251));
      }
    } else {
      assert(net_https_size() == 5 && !memcmp(output, "hello", 5));
    }
  } else {
    assert(net_https_state() == HTTPS_FAILED);
  }
  net_https_cancel();
  assert(!connection);
  puts("HTTPS verification/fragmentation/ownership PASS");
}
