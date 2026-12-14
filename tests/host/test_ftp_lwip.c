// Actual raw lwIP binding, synthetic Ethernet/TCP peers and delayed storage.
#include "ftp.h"
#include "tcp_diag.h"
#include "net_ip.h"
#include "ip_fixtures.h"
#include "lwip/prot/tcp.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/memp.h"
#include "lwip/stats.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint8_t mac[6] = {2, 1, 2, 3, 4, 5};
static uint32_t now;
static unsigned connections;
static void events(void) {
  FtpEvent e;
  while (ftp_event_pop(&e)) {
    if (e.type == FTP_EVENT_CONNECTED) {
      assert(!memcmp(e.peer, ipt_server, 4));
      ++connections;
    }
  }
}

typedef struct {
  uint16_t local;
  uint16_t remote;
  uint32_t seq;
  uint32_t ack;
  uint8_t data[8192];
  size_t n;
  bool reset;
  bool fin;
  bool hold;
  bool foreign;
} Peer;

static Peer peers[8];
static uint32_t be32(const uint8_t *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
         p[3];
}

static void put32(uint8_t *p, uint32_t n) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = (uint8_t)(n >> (24 - 8 * i));
  }
}

static uint16_t sum(const uint8_t *ip, size_t n) {
  uint8_t b[1600] = {0};
  memcpy(b, ip + 12, 8);
  b[9] = 6;
  ipt_be16(b + 10, (unsigned)n);
  memcpy(b + 12, ip + 20, n);
  return ipt_sum(b, n + 12);
}

static void send_packet(Peer *c, unsigned flags, const void *data, size_t n) {
  uint8_t b[1506] = {0};
  assert(n <= 1400);
  memcpy(b, mac, 6);
  memcpy(b + 6, ipt_server_mac, 6);
  b[12] = 8;
  uint8_t *ip = b + 14, *tcp = ip + 20;
  ip[0] = 0x45;
  ip[8] = 64;
  ip[9] = 6;
  ipt_be16(ip + 2, (unsigned)n + 40);
  memcpy(ip + 12, ipt_server, 4);
  if (c->foreign) {
    ip[15] = 9;
  }
  memcpy(ip + 16, ipt_lease, 4);
  ipt_be16(ip + 10, ipt_sum(ip, 20));
  ipt_be16(tcp, c->remote);
  ipt_be16(tcp + 2, c->local);
  put32(tcp + 4, c->seq);
  put32(tcp + 8, c->ack);
  tcp[12] = 0x50;
  tcp[13] = (uint8_t)flags;
  ipt_be16(tcp + 14, 8192);
  if (flags & TCP_URG) {
    ipt_be16(tcp + 18, (unsigned)n); /* Pointer just past urgent payload. */
  }
  if (n) {
    memcpy(tcp + 20, data, n);
  }
  ipt_be16(tcp + 16, sum(ip, n + 20));
  net_ip_input(b, n + 54);
  c->seq += (uint32_t)n + !!(flags & TCP_SYN) + !!(flags & TCP_FIN);
}

static void drain(void) {
  size_t n;
  const uint8_t *p;
  unsigned rounds = 0;
  while ((p = net_ip_tx_peek(&n))) {
    assert(++rounds < 1000);
    uint8_t b[1506];
    memcpy(b, p, n);
    net_ip_tx_submitted();
    p = b;
    if (n < 54 || p[23] != 6) {
      continue;
    }
    const uint8_t *t = p + 34;
    unsigned port = (unsigned)t[2] * 256 + t[3];
    Peer *c = NULL;
    for (unsigned i = 0; i < 8; ++i) {
      if (peers[i].remote == port) {
        c = &peers[i];
      }
    }
    assert(c);
    unsigned length = (unsigned)p[16] * 256 + p[17], head = (t[12] >> 4) * 4,
             flags = t[13];
    assert(!sum(p + 14, length - 20));
    size_t bytes = length - 20 - head;
    if (flags & TCP_RST) {
      c->reset = true;
      continue;
    }
    if (flags & TCP_SYN) {
      c->ack = be32(t + 4) + 1;
    }
    if (bytes && be32(t + 4) == c->ack) {
      assert(c->n + bytes < sizeof(c->data));
      memcpy(c->data + c->n, t + head, bytes);
      c->n += bytes;
      c->data[c->n] = 0;
      c->ack += (uint32_t)bytes;
    }
    if (flags & TCP_FIN) {
      c->fin = true;
      ++c->ack;
    }
    if (!c->hold && (bytes || (flags & (TCP_SYN | TCP_FIN)))) {
      send_packet(c, TCP_ACK, NULL, 0);
    }
  }
}

static void tick(unsigned n) {
  while (n--) {
    now += 5;
    net_ip_tick(now);
    ftp_server_tick(now);
    drain();
    events();
  }
}

typedef struct {
  FtpOp op;
  unsigned delay;
  unsigned opens;
  unsigned closes;
  bool upload;
  size_t bytes;
  size_t pending;
  uint8_t contents[16384], copy[FTP_CHUNK];
} Disk;

static Disk disks[2];
static bool begin(void *ctx, FtpOp op, const char *path) {
  Disk *d = ctx;
  assert(!d->op && path[0] == '/');
  d->op = op;
  d->delay = 3;
  if (op == FTP_STAT) {
    d->upload = !strcmp(path, "/upload");
  }
  return true;
}

static bool upload(void *ctx,
                   FtpOp op,
                   const char *path,
                   const char *temp,
                   const uint8_t *p,
                   size_t n) {
  Disk *d = ctx;
  assert(ftp_upload_temp_name(strrchr(temp, '/') + 1) && n <= FTP_CHUNK);
  d->pending = n;
  memcpy(d->copy, p, n);
  return begin(ctx, op, path);
}

static bool poll(void *ctx, FtpFsResult *r) {
  Disk *d = ctx;
  if (d->delay) {
    --d->delay;
    return false;
  }
  memset(r, 0, sizeof(*r));
  if (d->op == FTP_STAT) {
    r->size = 17;
    if (d->upload) {
      r->error = FTP_UPLOAD_MISSING;
    }
  }
  if (d->op == FTP_UPLOAD_WRITE) {
    r->bytes = (uint32_t)d->pending;
    assert(d->bytes + d->pending <= sizeof(d->contents));
    memcpy(d->contents + d->bytes, d->copy, d->pending);
    d->bytes += d->pending;
  }
  if (d->op == FTP_READ) {
    r->bytes = 17;
    memset(r->data, 42, 17);
  }
  if (d->op == FTP_UPLOAD_CREATE) {
    d->bytes = 0;
  }
  if (d->op == FTP_OPEN || d->op == FTP_UPLOAD_CREATE) {
    ++d->opens;
  }
  if (d->op == FTP_CLOSE) {
    ++d->closes;
  }
  d->op = 0;
  return true;
}

static void connect_peer(unsigned i, uint16_t local) {
  Peer *c = &peers[i];
  *c = (Peer){.local = local,
              .remote = (uint16_t)(55000 + i),
              .seq = 1000 + i * 100,
              .foreign = i == 5};
  send_packet(c, TCP_SYN, NULL, 0);
  drain();
  tick(2);
}

static void command(unsigned i, const char *s) {
  send_packet(&peers[i], TCP_ACK | TCP_PSH, s, strlen(s));
  tick(12);
}

static unsigned epsv(unsigned i) {
  peers[i].n = 0;
  command(i, "EPSV\r\n");
  const char *p = strstr((char *)peers[i].data, "(|||");
  if (!p) {
    fprintf(stderr,
            "EPSV after %u transfers: %s",
            (unsigned)ftp_server_result()->transfers,
            peers[i].data);
  }
  assert(p);
  unsigned port = 0;
  assert(sscanf(p, "(|||%u|)", &port) == 1);
  return port;
}

// Exhaust the actual lwIP PCB pool, then feed a SYN through Ethernet/IP/TCP.
// tcp_listen_input must report accept(NULL, ERR_MEM) without consuming the
// listener or existing sessions. Free the test allocations before retrying.
static void accept_allocation_failure(uint16_t port) {
  struct tcp_pcb_listen *listener = tcp_listen_pcbs.listen_pcbs;
  while (listener && listener->local_port != port) {
    listener = listener->next;
  }
  assert(listener);
  void *held[MEMP_NUM_TCP_PCB];
  unsigned count = 0;
  while (count < MEMP_NUM_TCP_PCB &&
         (held[count] = memp_malloc(MEMP_TCP_PCB))) {
    ++count;
  }
  assert(count && !memp_malloc(MEMP_TCP_PCB));
  // Avoid tcp_alloc reclaiming an unrelated closing connection: test only
  // allocation failure, not the separate priority-based eviction policy.
  uint8_t priority = listener->prio;
  listener->prio = TCP_PRIO_MIN;
  unsigned errors = lwip_stats.tcp.memerr;
  peers[6] = (Peer){.local = port, .remote = 55006, .seq = 1600};
  send_packet(&peers[6], TCP_SYN, NULL, 0);
  assert(lwip_stats.tcp.memerr > errors);
  assert(listener->state == LISTEN && listener->local_port == port);
  listener->prio = priority;
  for (unsigned i = 0; i < count; ++i) {
    memp_free(MEMP_TCP_PCB, held[i]);
  }
  drain();
  assert(!peers[6].n && !peers[6].reset);
}

static struct tcp_pcb *peer_pcb(unsigned peer) {
  for (struct tcp_pcb *pcb = tcp_active_pcbs; pcb; pcb = pcb->next) {
    if (pcb->remote_port == peers[peer].remote) {
      return pcb;
    }
  }
  return NULL;
}

// Completing a handshake must not notify FTP until the ACK's sequence is
// acceptable. Cover empty/data-bearing ACKs and receive-window wraparound.
static void handshake_sequence_validation(void) {
  unsigned baseline = connections;
  for (unsigned test = 0; test < 2; ++test) {
    Peer *peer = &peers[7];
    *peer = (Peer){.local = 21,
                   .remote = (uint16_t)(56000 + test),
                   .seq = test ? UINT32_MAX - 100 : 1000,
                   .hold = true};
    send_packet(peer, TCP_SYN, NULL, 0);
    drain();
    assert(peer_pcb(7) && peer_pcb(7)->state == SYN_RCVD);
    uint32_t valid_sequence = peer->seq;
    peer->seq += TCP_WND + 1;
    send_packet(peer, TCP_ACK, test ? "x" : NULL, test);
    tick(1);
    assert(connections == baseline + test && !peer->n);
    assert(peer_pcb(7) && peer_pcb(7)->state == SYN_RCVD);
    peer->seq = valid_sequence;
    peer->hold = false;
    send_packet(peer, TCP_ACK, NULL, 0);
    tick(2);
    assert(connections == baseline + test + 1);
    assert(strstr((char *)peer->data, "220"));
    send_packet(peer, TCP_RST | TCP_ACK, NULL, 0);
    tick(2);
    assert(!peer_pcb(7));
  }
}

static void retained_control_at_session_limit(bool reset_one) {
  struct tcp_pcb *controls[2] = {peer_pcb(0), peer_pcb(1)};
  tcpwnd_size_t send_buffers[2];
  unsigned pool_before = lwip_stats.memp[MEMP_PBUF_POOL]->used;
  for (unsigned peer = 0; peer < 2; ++peer) {
    assert(controls[peer]);
    send_buffers[peer] = controls[peer]->snd_buf;
    // Force the adapter's existing send-space backpressure check. Receive
    // packets still traverse real Ethernet/IP/TCP and real raw callbacks.
    controls[peer]->snd_buf = 0;
    peers[peer].n = 0;
    peers[peer].data[0] = 0;
    send_packet(&peers[peer], TCP_ACK | TCP_PSH, "NOOP\r\nNOOP\r\n", 12);
    send_packet(&peers[peer], TCP_ACK | TCP_PSH, "NOOP\r\n", 6);
    assert(controls[peer]->refused_data);
  }
  tick(4);
  assert(controls[0]->refused_data && controls[1]->refused_data);
  assert(lwip_stats.memp[MEMP_PBUF_POOL]->used >= pool_before + 4);
  unsigned rejected_peer = reset_one ? 6 : 7;
  connect_peer(rejected_peer, 21);
  assert(
      strstr((char *)peers[rejected_peer].data, "421 Session limit reached"));
  if (reset_one) {
    send_packet(&peers[0], TCP_RST | TCP_ACK, NULL, 0);
    tick(4);
    assert(!peer_pcb(0));
    assert(lwip_stats.memp[MEMP_PBUF_POOL]->used == pool_before + 2);
  }
  for (unsigned peer = reset_one ? 1 : 0; peer < 2; ++peer) {
    controls[peer]->snd_buf = send_buffers[peer];
  }
  tick(100);  // Includes lwIP's refused-data retry timer.
  for (unsigned peer = reset_one ? 1 : 0; peer < 2; ++peer) {
    assert(!controls[peer]->refused_data);
    assert(!strcmp((char *)peers[peer].data, "200 OK\r\n200 OK\r\n200 OK\r\n"));
    assert(controls[peer]->rcv_wnd == TCP_WND);
    assert(!peers[peer].reset);
  }
  assert(lwip_stats.memp[MEMP_PBUF_POOL]->used == pool_before);
  if (reset_one) {
    connect_peer(0, 21);
    assert(strstr((char *)peers[0].data, "220"));
  }
}

static void deferred_fin_allocation(void) {
  unsigned port = epsv(0);
  connect_peer(3, (uint16_t)port);
  peers[3].hold = true;
  command(0, "RETR /file\r\n");
  tick(20);
  assert(peers[3].n == 17 && !peers[3].fin);
  struct tcp_pcb *data = peer_pcb(3);
  assert(data && data->state == ESTABLISHED);
  void *held[MEMP_NUM_TCP_SEG];
  unsigned count = 0;
  while (count < MEMP_NUM_TCP_SEG &&
         (held[count] = memp_malloc(MEMP_TCP_SEG))) {
    ++count;
  }
  assert(count && !memp_malloc(MEMP_TCP_SEG));
  // ACK frees the last data segment; reclaim that slot before close attempts
  // to allocate a FIN. No fake tcp_close implementation is involved.
  send_packet(&peers[3], TCP_ACK, NULL, 0);
  while (count < MEMP_NUM_TCP_SEG &&
         (held[count] = memp_malloc(MEMP_TCP_SEG))) {
    ++count;
  }
  ftp_server_tick(now + 1);
  assert(data->state == ESTABLISHED && (data->flags & TF_CLOSEPEND));
  assert(!data->callback_arg && !data->recv && !data->sent && !data->errf);
  assert(!peers[3].fin && !peers[3].reset);
  for (unsigned index = 0; index < count; ++index) {
    memp_free(MEMP_TCP_SEG, held[index]);
  }
  peers[3].hold = false;
  tick(100);
  assert(peers[3].fin && !peers[3].reset);
  assert(strstr((char *)peers[0].data, "226 Transfer complete"));
}

static void idle_timeout_reply(void) {
  peers[0].n = 0;
  peers[0].data[0] = 0;
  struct tcp_pcb *control = peer_pcb(0);
  assert(control);
  tcpwnd_size_t send_buffer = control->snd_buf;
  control->snd_buf = 0;
  now += 300001;
  ftp_server_tick(now);
  drain();
  assert(!peers[0].fin && !peers[0].reset && !peers[0].n);
  control->snd_buf = send_buffer;
  tick(5);
  assert(strstr((char *)peers[0].data, "421 Idle timeout"));
  assert(peers[0].fin && !peers[0].reset);
}

static bool in_time_wait(const Peer *peer) {
  for (const struct tcp_pcb *pcb = tcp_tw_pcbs; pcb; pcb = pcb->next) {
    if (pcb->local_port == peer->local && pcb->remote_port == peer->remote) {
      return true;
    }
  }
  return false;
}

// Let the server send FIN first, then close the client side. Each completed
// download must leave a real TIME_WAIT tuple behind before the next EPSV.
static void passive_churn(const FtpConfig *cfg) {
  for (unsigned done = 0; done < 2000;) {
    if (done == 0 || done == 1000) {
      unsigned i = done == 0 ? 0 : 1;
      connect_peer(i, cfg->port);
      command(i, "USER user\r\nPASS password\r\nTYPE I\r\n");
      assert(strstr((char *)peers[i].data, "230"));
    }
    // Refresh the synthetic peer's ARP entry during the long run.
    if (done % 100 == 0) {
      uint8_t arp[60];
      net_ip_input(arp, ipt_arp(arp, mac, false));
      drain();
    }
    if (done == 1) {
      // Replace three unused listeners to wrap the cursor. Only the first
      // port has a TIME_WAIT connection, so the next EPSV must skip it.
      for (unsigned offset = 1; offset < 4; ++offset) {
        assert(epsv(0) == (unsigned)cfg->first + offset);
      }
    }
    unsigned count = done < 1000 ? 1 : 2;
    for (unsigned i = 0; i < count; ++i) {
      unsigned port = epsv(i);
      assert(port == cfg->first + (done + i) % 4);
      if (done == 4) {
        // Rebinding the listener must leave the first tuple intact.
        assert(in_time_wait(&(Peer){.local = cfg->first, .remote = 30000}));
      }
      Peer *data = &peers[3 + i];
      *data = (Peer){.local = (uint16_t)port,
                     .remote = (uint16_t)(30000 + done + i),
                     .seq = 1000};
      send_packet(data, TCP_SYN, NULL, 0);
      drain();
      tick(2);
      assert(peer_pcb(3 + i) && !data->reset);
    }
    for (unsigned i = 0; i < count; ++i) {
      peers[i].n = 0;
      const char request[] = "RETR /small\r\n";
      send_packet(&peers[i], TCP_ACK | TCP_PSH, request, sizeof(request) - 1);
    }
    tick(40);
    for (unsigned i = 0; i < count; ++i) {
      Peer *data = &peers[3 + i];
      assert(data->fin && !data->reset && data->n == 17);
      for (size_t j = 0; j < data->n; ++j) {
        assert(data->data[j] == 42);
      }
      assert(strstr((char *)peers[i].data, "226 Transfer complete"));
      send_packet(data, TCP_FIN | TCP_ACK, NULL, 0);
      drain();
      assert(in_time_wait(data));
    }
    done += count;
    assert(ftp_server_result()->transfers == done);
  }
  // Three reusable bound sockets plus a fourth listener (then live data
  // connection) leave no safe port. Check both cases on the fallback pass.
  struct tcp_pcb *reserved[3];
  for (unsigned i = 0; i < 3; ++i) {
    reserved[i] = tcp_new();
    assert(reserved[i]);
    ip_set_option(reserved[i], SOF_REUSEADDR);
    assert(tcp_bind(reserved[i], IP_ANY_TYPE, cfg->first + i) == ERR_OK);
  }
  assert(epsv(0) == cfg->last);
  for (unsigned i = 0; i < 2; ++i) {
    if (i) {
      connect_peer(3, cfg->last);
      assert(peer_pcb(3));
    }
    peers[1].n = 0;
    command(1, "EPSV\r\n");
    assert(strstr((char *)peers[1].data, "425 No passive port available"));
  }
  for (unsigned i = 0; i < 3; ++i) {
    tcp_abort(reserved[i]);
  }
  assert(epsv(1) == cfg->first);
  ftp_server_stop();
  tick(10);
  assert(ftp_server_drained());
  net_ip_stop();
  puts(
      "Four passive ports: 1000 sequential and 1000 concurrent downloads "
      "passed");
}

int main(int argc, char **argv) {
  bool manual = argc == 2 && !strcmp(argv[1], "--static");
  NetIpConfig ip_config = {.manual = true,
                           .address = {192, 0, 2, 42},
                           .netmask = {255, 255, 255, 0}};
  uint8_t pmk[32] = {1}, nonce[32] = {2};
  assert(net_tcp_seed(pmk, nonce) &&
         net_ip_start(mac, 1234, now, manual ? &ip_config : NULL));
  size_t n;
  const uint8_t *p = net_ip_tx_peek(&n);
  uint8_t xid[4], b[600];
  if (!manual) {
    assert(p && ipt_dhcp_type(p, n) == 1);
    memcpy(xid, p + 46, 4);
    net_ip_tx_submitted();
    net_ip_input(b, ipt_reply(b, mac, xid, 2));
    drain();
    net_ip_input(b, ipt_reply(b, mac, xid, 5));
  }
  for (unsigned i = 0; i < 750 && !net_ip_result()->ready; ++i) {
    now += 20;
    net_ip_tick(now);
    drain();
  }
  assert(net_ip_result()->ready);
  net_ip_input(b, ipt_arp(b, mac, false));
  drain();
  FtpConfig cfg = {.user = "user",
                   .password = "password",
                   .port = 21,
                   .first = 1,
                   .last = 20,
                   .sessions = 2};
  FtpIo io[2] = {
      {.fs_ctx = &disks[0], .begin = begin, .poll = poll, .upload = upload},
      {.fs_ctx = &disks[1], .begin = begin, .poll = poll, .upload = upload}};
  if (argc == 2 && !strcmp(argv[1], "--passive-churn")) {
    cfg.first = UINT16_MAX - 3;
    cfg.last = UINT16_MAX;
    assert(ftp_server_start(now, &cfg, io));
    passive_churn(&cfg);
    return 0;
  }
  assert(ftp_server_start(now, &cfg, io));
  handshake_sequence_validation();
  unsigned handshake_connections = connections;
  accept_allocation_failure(21);
  connect_peer(0, 21);
  connect_peer(1, 21);
  connect_peer(2, 21);
  assert(strstr((char *)peers[0].data, "220") &&
         strstr((char *)peers[1].data, "220") &&
         strstr((char *)peers[2].data, "421"));
  retained_control_at_session_limit(false);
  retained_control_at_session_limit(true);
  // Two initial controls and one replacement after the handshake regressions.
  assert(connections == handshake_connections + 3);
  unsigned established_controls = connections;
  command(0, "USER user\r\nPASS password\r\nTYPE I\r\n");
  // Changing stored credentials keeps the authenticated first client alive,
  // but invalidates a USER accepted under the previous credential pair.
  command(1, "USER user\r\n");
  strcpy(cfg.user, "edited-user");
  strcpy(cfg.password, "edited-password");
  ftp_server_credentials_changed();
  peers[1].n = 0;
  command(1, "PASS edited-password\r\n");
  assert(strstr((char *)peers[1].data, "530"));
  peers[1].n = 0;
  command(1, "USER edited-user\r\nPASS edited-password\r\n");
  assert(strstr((char *)peers[1].data, "230"));
  peers[0].n = 0;
  command(0, "PWD\r\n");
  assert(strstr((char *)peers[0].data, "257"));
  strcpy(cfg.user, "user");
  strcpy(cfg.password, "password");
  ftp_server_credentials_changed();
  command(1, "USER user\r\nPASS password\r\nTYPE I\r\n");
  command(0, "PASV\r\n");
  assert(strstr((char *)peers[0].data, "(192,0,2,42,"));
  unsigned a = epsv(0), c = epsv(1);
  assert(a != c);
  accept_allocation_failure((uint16_t)a);
  uint8_t arp[60];
  size_t an = ipt_arp(arp, mac, false);
  arp[31] = 9;
  net_ip_input(arp, an);
  drain();
  connect_peer(5, (uint16_t)a);
  assert(peers[5].reset); /* Foreign peer must not consume the listener. */
  connect_peer(3, (uint16_t)a);
  connect_peer(4, (uint16_t)c);
  peers[3].hold = true;
  peers[0].n = peers[1].n = 0;
  command(0, "RETR /first\r\n");
  command(1, "RETR /second\r\n");
  tick(40);
  assert(peers[3].n == 17 && peers[4].n == 17);
  FtpClientView view;
  assert(ftp_server_client_view(0, &view) && view.transferring && !view.bytes &&
         view.download_total == 17 && view.transfer_id && !view.uploading &&
         !view.listing);
  uint64_t first_transfer = view.transfer_id;
  uint64_t first_session = view.session_id;
  assert(ftp_server_client_view(1, &view) && !view.transferring &&
         !view.download_total);
  assert(!strstr((char *)peers[0].data, "226"));
  assert(strstr((char *)peers[1].data, "226"));
  peers[3].hold = false;
  send_packet(&peers[3], TCP_ACK, NULL, 0);
  tick(12);
  assert(strstr((char *)peers[0].data, "226"));
  assert(ftp_server_result()->transfers == 2 &&
         ftp_server_result()->acked == 34);
  command(0, "NOOP\r\n");
  assert(strstr((char *)peers[0].data, "200"));
  // Real receive windows: hold credit until disk writes, including a pbuf
  // larger than one storage chunk followed by FIN.
  cfg.writes = true;
  assert(ftp_upload_unlock(&cfg));
  unsigned up = epsv(0);
  connect_peer(3, (uint16_t)up);
  command(0, "STOR /upload\r\n");
  uint8_t payload[1400];
  for (unsigned i = 0; i < sizeof(payload); ++i) {
    payload[i] = (uint8_t)i;
  }
  struct tcp_pcb *pcb = tcp_active_pcbs;
  while (pcb && pcb->local_port != up) {
    pcb = pcb->next;
  }
  assert(pcb);
  tcpwnd_size_t window = pcb->rcv_wnd;
  peers[0].n = 0;
  // A burst may arrive before the next application tick. No additional peer
  // packet or 250ms TCP retry should be required after storage frees capacity.
  send_packet(&peers[3], TCP_ACK | TCP_PSH, payload, 1024);
  send_packet(&peers[3], TCP_ACK | TCP_PSH, payload + 1024, 376);
  drain();
  assert(pcb->rcv_wnd == window - sizeof(payload));
  tick(2);
  assert(pcb->rcv_wnd == window - sizeof(payload));
  tick(18);
  assert(disks[0].bytes == sizeof(payload));
  send_packet(&peers[3], TCP_ACK | TCP_FIN, NULL, 0);
  tick(40);
  assert(disks[0].bytes == sizeof(payload) &&
         !memcmp(disks[0].contents, payload, sizeof(payload)));
  assert(ftp_server_result()->received == sizeof(payload) &&
         ftp_server_result()->written == sizeof(payload) &&
         ftp_server_result()->synced == sizeof(payload));
  assert(ftp_server_result()->uploads == 1 &&
         strstr((char *)peers[0].data, "226 Transfer complete"));
  // Full-window bursts and wraparound drain through delayed writes, without
  // refusing input or holding packet-pool allocations during storage latency.
  up = epsv(0);
  connect_peer(3, (uint16_t)up);
  command(0, "STOR /upload\r\n");
  uint8_t burst[6145];
  for (unsigned i = 0; i < sizeof(burst); ++i) {
    burst[i] = (uint8_t)(i * 37);
  }
  for (unsigned i = 0; i < 3; ++i) {
    send_packet(&peers[3], TCP_ACK | TCP_PSH, burst + i * 1024, 1024);
  }
  tick(30);
  assert(disks[0].bytes == 3072);
  for (unsigned i = 3; i < 6; ++i) {
    send_packet(&peers[3], TCP_ACK | TCP_PSH, burst + i * 1024, 1024);
  }
  send_packet(&peers[3], TCP_ACK | TCP_PSH, burst + 6144, 1);
  send_packet(&peers[3], TCP_ACK | TCP_FIN, NULL, 0);
  tick(60);
  assert(disks[0].bytes == sizeof(burst) &&
         !memcmp(disks[0].contents, burst, sizeof(burst)));
  assert(ftp_server_result()->uploads == 2 &&
         ftp_server_result()->rx_buffer_high == 3073);
  assert(!ftp_server_result()->rx_refused && !ftp_server_result()->rx_retries);
  // Keep a real lwIP upload progressing for 210 simulated seconds, then
  // open a fresh passive connection and immediately RETR on the same control
  // session. Exercise the reported handoff beyond the old lifetime thresholds.
  up = epsv(0);
  connect_peer(3, (uint16_t)up);
  command(0, "STOR /upload\r\n");
  for (unsigned i = 0; i < 21; ++i) {
    now += 10000;
    net_ip_tick(now);
    ftp_server_tick(now);
    drain();
    events();
    send_packet(&peers[3], TCP_ACK | TCP_PSH, payload, 700);
    tick(20);
  }
  send_packet(&peers[3], TCP_ACK | TCP_FIN, NULL, 0);
  tick(60);
  assert(disks[0].bytes == 14700 && ftp_server_result()->uploads == 3);
  for (unsigned repeat = 0; repeat < 3; ++repeat) {
    unsigned down = epsv(0);
    connect_peer(3, (uint16_t)down);
    peers[0].n = 0;
    command(0, "RETR /first\r\n");
    tick(40);
    assert(!peers[3].reset && peers[3].n == 17 &&
           strstr((char *)peers[0].data, "226 Transfer complete"));
    send_packet(&peers[3], TCP_ACK | TCP_FIN, NULL, 0);
    tick(4);
  }
  assert(connections == established_controls);
  // Real TCP URG/IP/DM framing reaches the normal lwIP raw receive callback.
  // Cancel a blocked download, keep the same control session, then transfer.
  up = epsv(0);
  connect_peer(3, (uint16_t)up);
  peers[3].hold = true;
  peers[0].n = 0;
  command(0, "RETR /first\r\n");
  tick(20);
  assert(!strstr((char *)peers[0].data, "226"));
  assert(ftp_server_client_view(0, &view) && view.transferring &&
         view.transfer_id != first_transfer);
  const uint8_t interrupt[] = {255, 244, 255}, mark = 242;
  send_packet(&peers[0], TCP_ACK | TCP_PSH, interrupt, sizeof(interrupt));
  tick(2);
  send_packet(&peers[0], TCP_ACK | TCP_URG, &mark, 1);
  tick(2);
  command(0, "ABOR\r\n");
  tick(30);
  assert(peers[3].reset && !peers[0].reset && !peers[0].fin);
  assert(strstr((char *)peers[0].data,
                "426 Transfer aborted\r\n226 Abort complete") &&
         !ftp_server_result()->malformed);
  command(0, "NOOP\n");
  assert(strstr((char *)peers[0].data, "200 OK"));
  up = epsv(0);
  connect_peer(3, (uint16_t)up);
  command(0, "RETR /first\r\n");
  tick(30);
  assert(peers[3].n == 17 &&
         strstr((char *)peers[0].data, "226 Transfer complete") &&
         connections == established_controls);
  // ASCII receive credit counts wire bytes, including split CRLF/CR-NUL;
  // a pending CR holds exactly one byte until written or EOF.
  command(0, "TYPE A\r\n");
  up = epsv(0);
  connect_peer(3, (uint16_t)up);
  command(0, "STOR /ascii\r\n");
  pcb = tcp_active_pcbs;
  while (pcb && pcb->local_port != up) {
    pcb = pcb->next;
  }
  assert(pcb);
  window = pcb->rcv_wnd;
  uint64_t received = ftp_server_result()->received,
           written = ftp_server_result()->written;
  send_packet(&peers[3], TCP_ACK | TCP_PSH, "\r", 1);
  tick(20);
  assert(pcb->rcv_wnd == window - 1 && disks[0].bytes == 0);
  send_packet(&peers[3], TCP_ACK | TCP_PSH, "\n\r", 2);
  tick(20);
  assert(pcb->rcv_wnd == window - 1 && disks[0].bytes == 1 &&
         disks[0].contents[0] == '\n');
  send_packet(&peers[3], TCP_ACK | TCP_PSH, "\0z", 2);
  tick(20);
  assert(pcb->rcv_wnd == window && disks[0].bytes == 3 &&
         !memcmp(disks[0].contents, "\n\rz", 3));
  // Enough shrinking data to exhaust the window if disk-byte credit were
  // used by mistake. Every burst must replenish its complete wire size.
  for (unsigned i = 0; i < sizeof(payload); i += 2) {
    payload[i] = '\r';
    payload[i + 1] = '\n';
  }
  for (unsigned i = 0; i < 12; ++i) {
    send_packet(&peers[3], TCP_ACK | TCP_PSH, payload, sizeof(payload));
    tick(30);
    assert(pcb->rcv_wnd == window);
  }
  send_packet(&peers[3], TCP_ACK | TCP_PSH, "\r", 1);
  send_packet(&peers[3], TCP_ACK | TCP_FIN, NULL, 0);
  tick(60);
  assert(disks[0].bytes == 8404 && disks[0].contents[8403] == '\r');
  assert(ftp_server_result()->received - received == 16806 &&
         ftp_server_result()->written - written == 8404);
  assert(strstr((char *)peers[0].data, "226 Transfer complete"));
  // A FIN followed by RST completes only if all buffered bytes have reached
  // the core. Exercise both sides of that boundary through actual callbacks.
  command(0, "TYPE I\r\n");
  for (unsigned complete = 0; complete < 2; ++complete) {
    up = epsv(0);
    connect_peer(3, (uint16_t)up);
    command(0, "STOR /upload\r\n");
    peers[0].n = 0;
    peers[0].data[0] = 0;
    send_packet(&peers[3],
                TCP_ACK | TCP_PSH | TCP_FIN,
                payload,
                complete ? 17 : sizeof(payload));
    tick(1);
    send_packet(&peers[3], TCP_RST | TCP_ACK, NULL, 0);
    tick(60);
    if (complete) {
      assert(disks[0].bytes == 17 && !memcmp(disks[0].contents, payload, 17) &&
             strstr((char *)peers[0].data, "226 Transfer complete"));
    } else {
      assert(strstr((char *)peers[0].data, "426") &&
             !strstr((char *)peers[0].data, "226 Transfer complete"));
    }
  }
  // Close while application-owned receive bytes are still pending.
  up = epsv(1);
  connect_peer(4, (uint16_t)up);
  command(1, "STOR /upload\r\n");
  send_packet(&peers[4], TCP_ACK | TCP_PSH, payload, sizeof(payload));
  drain();
  tick(1);
  // Reset one control connection; another client stays usable.
  send_packet(&peers[0], TCP_RST | TCP_ACK, NULL, 0);
  tick(10);
  command(1, "NOOP\r\n");
  assert(!peers[1].reset);
  if (!manual) {
    assert(ftp_server_client_view(1, &view) && view.uploading);
    assert(ftp_server_disconnect(1, view.session_id));
    tick(10);
    assert(peers[1].reset && !ftp_server_client_view(1, &view));
  }
  if (manual) {
    net_ip_input(b, ipt_arp(b, mac, true));
    drain();
    net_ip_input(b, ipt_arp(b, mac, true));
    assert(net_ip_result()->address_conflict && !net_ip_result()->ready &&
           !ftp_server_start(now, &cfg, io));
  } else {
    ftp_server_stop();
  }
  for (unsigned i = 0; i < 40 && !ftp_server_drained(); ++i) {
    tick(1);
  }
  assert(ftp_server_drained());
  FtpResult completed = *ftp_server_result();
  assert(completed.stopped && !completed.running && completed.transfers);
  uint16_t saved_sessions = cfg.sessions;
  cfg.sessions = 0;  // The drained server must no longer consult its old owner.
  assert(ftp_server_result()->transfers == completed.transfers &&
         ftp_server_result()->written == completed.written);
  cfg.sessions = saved_sessions;
  assert(disks[0].opens == disks[0].closes &&
         disks[1].opens == disks[1].closes);
  if (!manual) {
    cfg.port = 2222;
    cfg.first = 40000;
    cfg.last = 40003;
    cfg.sessions = 1;
    strcpy(cfg.mdns_hostname, "changed-server");
    assert(ftp_server_restart(now, &cfg, io));
    assert(ftp_server_result()->transfers == completed.transfers);
    assert(net_ip_result()->ready && net_ip_mdns_result()->port == 2222);
    connect_peer(4, 21);
    assert(peers[4].reset);
    connect_peer(0, 2222);
    command(0, "USER user\r\nPASS password\r\n");
    assert(strstr((char *)peers[0].data, "230"));
    unsigned port = epsv(0);
    assert(port >= 40000 && port <= 40003);
    connect_peer(1, 2222);
    assert(strstr((char *)peers[1].data, "421 Session limit"));
    ftp_server_stop();
    for (unsigned i = 0; i < 40 && !ftp_server_drained(); ++i) {
      tick(1);
    }
    assert(ftp_server_drained());
    cfg.port = 21;
    cfg.first = 1;
    cfg.last = 20;
    cfg.sessions = saved_sessions;
    cfg.mdns_hostname[0] = 0;
  }
  net_ip_stop();
  const NetIpResult *r = net_ip_result();
  assert(!r->mem_used && !r->pbuf_used && !r->tcp_used && !r->tcp_listen_used &&
         !r->tcp_seg_used);
  // IP restart requires a fresh lease before a new FTP listener.
  assert(!ftp_server_start(now, &cfg, io));
  assert(net_ip_start(mac, 4321, now, NULL));
  p = net_ip_tx_peek(&n);
  assert(p && ipt_dhcp_type(p, n) == 1);
  memcpy(xid, p + 46, 4);
  net_ip_tx_submitted();
  net_ip_input(b, ipt_reply(b, mac, xid, 2));
  drain();
  net_ip_input(b, ipt_reply(b, mac, xid, 5));
  for (unsigned i = 0; i < 750 && !net_ip_result()->ready; ++i) {
    now += 20;
    net_ip_tick(now);
    drain();
  }
  assert(net_ip_result()->ready);
  net_ip_input(b, ipt_arp(b, mac, false));
  drain();
  cfg.unlocked = false;
  assert(ftp_server_start(now, &cfg, io));
  peers[3].reset = false;
  send_packet(&peers[3], TCP_ACK, payload, 17);
  drain();
  assert(peers[3].reset);
  connect_peer(0, 21);
  command(0,
          "USER user\r\nPASS password\r\nTYPE I\r\nEPSV\r\nSTOR /upload\r\n");
  assert(strstr((char *)peers[0].data, "550"));
  // A stale confirmation cannot terminate a new occupant of the same slot.
  assert(ftp_server_client_view(0, &view) && view.session_id != first_session);
  assert(!ftp_server_disconnect(0, first_session));
  connect_peer(6, 21);
  assert(ftp_server_client_view(1, &view));
  assert(ftp_server_disconnect(1, view.session_id));
  assert(!ftp_server_disconnect(1, view.session_id));
  tick(10);
  assert(peers[6].reset);
  command(0, "NOOP\r\n");
  assert(!peers[0].reset && strstr((char *)peers[0].data, "200 OK"));
  // Orderly final replies must survive unread pipelined bytes in both the
  // adapter's input pbuf and lwIP's refused_data. None are executed on close.
  const unsigned closing_peers[] = {1, 2, 6, 7};
  for (unsigned test = 0; test < 4; ++test) {
    unsigned peer = closing_peers[test];
    connect_peer(peer, 21);
    char commands[FTP_LINE + 100];
    if (test < 2) {
      strcpy(commands, "QUIT\r\nNOOP\r\n");
    } else if (test == 2) {
      strcpy(commands,
             "USER user\r\nPASS wrong\r\nPASS wrong\r\n"
             "PASS wrong\r\nNOOP\r\n");
    } else {
      memset(commands, 'x', FTP_LINE + 20);
      strcpy(commands + FTP_LINE + 20, "\r\nNOOP\r\n");
    }
    send_packet(&peers[peer], TCP_ACK | TCP_PSH, commands, strlen(commands));
    if (test != 0) {
      send_packet(&peers[peer], TCP_ACK | TCP_PSH | TCP_FIN, "NOOP\r\n", 6);
      struct tcp_pcb *control = tcp_active_pcbs;
      while (control && control->remote_port != peers[peer].remote) {
        control = control->next;
      }
      assert(control && control->refused_data);
    }
    tick(60);
    assert(peers[peer].fin && !peers[peer].reset &&
           !strstr((char *)peers[peer].data, "200 OK"));
    assert(strstr((char *)peers[peer].data,
                  test < 2    ? "221"
                  : test == 2 ? "530"
                              : "500"));
    if (test == 0) {
      send_packet(&peers[peer], TCP_ACK | TCP_FIN, NULL, 0);
      tick(2);
    }
  }
  deferred_fin_allocation();
  idle_timeout_reply();
  ftp_server_stop();
  for (unsigned i = 0; i < 40 && !ftp_server_drained(); ++i) {
    tick(1);
  }
  assert(ftp_server_drained());
  completed = *ftp_server_result();
  // A failed listener bind must not retain the attempted configuration or
  // destroy the prior completed service's diagnostic counters.
  FtpConfig *failed_config = malloc(sizeof(*failed_config));
  assert(failed_config);
  *failed_config = cfg;
  struct tcp_pcb *blocker = tcp_new();
  assert(blocker && tcp_bind(blocker, IP_ANY_TYPE, cfg.port) == ERR_OK);
  assert(!ftp_server_start(now, failed_config, io));
  free(failed_config);
  assert(ftp_server_result()->stopped &&
         ftp_server_result()->commands == completed.commands);
  tcp_abort(blocker);
  net_ip_stop();
  r = net_ip_result();
  assert(!r->mem_used && !r->pbuf_used && !r->tcp_used && !r->tcp_listen_used &&
         !r->tcp_seg_used);
  puts(
      "FTP actual lwIP: concurrent SYN/control/data, session limit421, "
      "separate passive ports, real ACK-gated226, RST isolation and cleanup "
      "passed");
}
