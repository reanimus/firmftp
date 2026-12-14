/* SPDX-License-Identifier: GPL-3.0-only */
#include "ftp.h"
#include "ftp_memory.h"
#include "net_ip.h"
#include "lwip/tcp.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/sys.h"
#include <string.h>

_Static_assert(TCP_WND <= UINT16_MAX && TCP_WND >= FTP_CHUNK,
               "Bounded FTP receive ring");
typedef struct {
  FtpSession ftp;
  struct tcp_pcb *control, *data, *passive;
  struct pbuf *input;
  uint16_t offset;
  uint16_t port;
  uint16_t upload_head;
  uint16_t upload_count;
  bool upload_fin;
  uint8_t upload_buffer[TCP_WND];
} Client;

static FTP_WORK Client clients[FTP_MAX_SESSIONS];
static struct tcp_pcb *listener;
static const FtpConfig *config;
static FtpResult total, restart_totals;
static unsigned turn;
static uint16_t next_passive_port;
static bool active;
static bool stopping;
static void detach(struct tcp_pcb *pcb) {
  tcp_arg(pcb, NULL);
  tcp_recv(pcb, NULL);
  tcp_sent(pcb, NULL);
  tcp_err(pcb, NULL);
  tcp_poll(pcb, NULL, 0);
}

static void unlisten(void *ctx) {
  Client *client = ctx;
  if (client->passive) {
    tcp_close(client->passive);
    client->passive = NULL;
  }
}

static void data_error(void *, err_t);
static err_t data_sent(void *, struct tcp_pcb *, u16_t);
static err_t data_rx(void *, struct tcp_pcb *, struct pbuf *, err_t);
static bool close_data(void *ctx, bool abort) {
  Client *client = ctx;
  client->upload_head = client->upload_count = 0;
  client->upload_fin = false;
  if (!client->data) {
    return true;
  }
  if (abort) {
    ftp_event_socket(
        &client->ftp, FTP_SOCKET_ABORT, 0, client->data->local_port);
    detach(client->data);
    tcp_abort(client->data);
    client->data = NULL;
    return true;
  }
  // Leave callbacks attached if close needs retry.
  struct tcp_pcb *pcb = client->data;
  detach(pcb);
  err_t e = tcp_close(pcb);
  if (e != ERR_OK) {
    tcp_arg(pcb, client);
    tcp_recv(pcb, data_rx);
    tcp_sent(pcb, data_sent);
    tcp_err(pcb, data_error);
    return false;
  }
  // tcp_close may free a PCB (e.g. CLOSE_WAIT); never dereference p now.
  client->data = NULL;
  return true;
}

static bool write_tcp(struct tcp_pcb *pcb, const void *data, size_t n) {
  if (!pcb || n > tcp_sndbuf(pcb)) {
    return false;
  }
  err_t e = tcp_write(pcb, data, (u16_t)n, TCP_WRITE_FLAG_COPY);
  if (e != ERR_OK) {
    return false;
  }
  tcp_output(pcb);
  return true;
}

static bool control_out(void *ctx, const void *p, size_t n) {
  return write_tcp(((Client *)ctx)->control, p, n);
}

static bool data_out(void *ctx, const void *p, size_t n) {
  return write_tcp(((Client *)ctx)->data, p, n);
}

static void data_error(void *ctx, err_t err) {
  Client *client = ctx;
  ftp_event_socket(&client->ftp, FTP_SOCKET_DATA_ERROR, err, client->port);
  client->data = NULL;
  ftp_data_lost(&client->ftp);
}

static err_t data_sent(void *ctx, struct tcp_pcb *pcb, u16_t n) {
  (void)pcb;
  Client *client = ctx;
  ftp_acked(&client->ftp, n);
  return client->data == pcb ? ERR_OK : ERR_ABRT;
}

static err_t data_rx(void *ctx,
                     struct tcp_pcb *pcb,
                     struct pbuf *packet,
                     err_t err) {
  Client *client = ctx;
  (void)pcb;
  if (err) {
    ftp_event_socket(&client->ftp, FTP_SOCKET_DATA_ERROR, err, client->port);
    if (packet) {
      pbuf_free(packet);
    }
    // This callback still owns a live PCB, unlike data_error(). Release it
    // even when the core has accepted EOF and will finish storage work.
    close_data(client, true);
    ftp_data_lost(&client->ftp);
    return ERR_ABRT;
  }
  if (packet) {
    // Fixed capacity equals the advertised receive window. Credit is returned
    // only after storage completes, so ordinary bursts fit without refusing a
    // pbuf (and waiting for lwIP's retry timer). No allocation in this
    // callback.
    if (packet->tot_len >
        sizeof(client->upload_buffer) - client->upload_count) {
      ++client->ftp.result.rx_refused;
      return ERR_MEM;
    }
    size_t tail = (client->upload_head + client->upload_count) %
                  sizeof(client->upload_buffer);
    size_t first = sizeof(client->upload_buffer) - tail;
    if (first > packet->tot_len) {
      first = packet->tot_len;
    }
    pbuf_copy_partial(packet, client->upload_buffer + tail, (u16_t)first, 0);
    pbuf_copy_partial(packet,
                      client->upload_buffer,
                      (u16_t)(packet->tot_len - first),
                      (u16_t)first);
    client->upload_count += packet->tot_len;
    if (client->upload_count > client->ftp.result.rx_buffer_high) {
      client->ftp.result.rx_buffer_high = client->upload_count;
    }
    pbuf_free(packet);
    return ERR_OK;
  }
  client->upload_fin = true;
  // A receiver may half-close its unused write direction. Remaining download
  // still requires ACKs. RST/error or progress deadline detects abandonment.
  return ERR_OK;
}

static err_t data_accept(void *ctx, struct tcp_pcb *pcb, err_t err) {
  Client *client = ctx;
  // lwIP reports SYN allocation failure through accept(NULL, ERR_MEM).
  // No PCB exists to inspect or abort; preserve the listener for a retry.
  if (!pcb) {
    ftp_event_socket(
        &client->ftp, FTP_SOCKET_REJECT, err ? err : ERR_ARG, client->port);
    return err ? err : ERR_ARG;
  }
  if (err || !client->control || client->data || !client->ftp.passive_port ||
      !ip_addr_cmp(&pcb->remote_ip, &client->control->remote_ip)) {
    ftp_event_socket(&client->ftp,
                     FTP_SOCKET_REJECT,
                     err                         ? err
                     : !client->control          ? 1
                     : client->data              ? 2
                     : !client->ftp.passive_port ? 3
                                                 : 4,
                     pcb->local_port);
    tcp_abort(pcb);
    return ERR_ABRT;
  }
  ftp_event_socket(&client->ftp, FTP_SOCKET_ACCEPT, 0, pcb->local_port);
  client->upload_fin = false;
  client->data = pcb;
  tcp_arg(pcb, client);
  tcp_recv(pcb, data_rx);
  tcp_err(pcb, data_error);
  tcp_sent(pcb, data_sent);
  tcp_nagle_disable(pcb);
  unlisten(client);
  ftp_connected(&client->ftp);
  return ERR_OK;
}

static bool port_used(uint16_t port, bool allow_time_wait) {
  // lwIP can allow two live bindings when both opt in to reuse. Always
  // exclude its listener, bound and active lists, including closing sockets.
  unsigned lists =
      allow_time_wait ? NUM_TCP_PCB_LISTS_NO_TIME_WAIT : NUM_TCP_PCB_LISTS;
  for (unsigned i = 0; i < lists; ++i) {
    for (const struct tcp_pcb *pcb = *tcp_pcb_lists[i]; pcb; pcb = pcb->next) {
      if (pcb->local_port == port) {
        return true;
      }
    }
  }
  return false;
}

static uint16_t passive(void *ctx, uint16_t first, uint16_t last) {
  Client *client = ctx;
  if (!first || last < first) {
    return 0;
  }
  // Share the cursor across sessions. Prefer unused ports so clients which
  // repeat a source port are less likely to hit an old TIME_WAIT tuple.
  uint32_t count = (uint32_t)last - first + 1;
  uint16_t port = next_passive_port;
  if (port < first || port > last) {
    port = first;
  }
  for (uint32_t attempt = 0; attempt < 2 * count; ++attempt) {
    uint16_t candidate = port;
    port = port == last ? first : port + 1;
    if (port_used(candidate, attempt >= count)) {
      continue;
    }
    struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (!pcb) {
      return 0;
    }
    ip_set_option(pcb, SOF_REUSEADDR);
    if (tcp_bind(pcb, IP_ANY_TYPE, candidate) != ERR_OK) {
      tcp_abort(pcb);
      continue;
    }
    struct tcp_pcb *l = tcp_listen(pcb);
    if (!l) {
      tcp_abort(pcb);
      return 0;
    }
    client->passive = l;
    client->port = candidate;
    next_passive_port = port;
    tcp_arg(l, client);
    tcp_accept(l, data_accept);
    ftp_event_socket(&client->ftp, FTP_SOCKET_LISTEN, 0, candidate);
    return candidate;
  }
  return 0;
}

static void discard(Client *client) {
  if (client->input) {
    pbuf_free(client->input);
  }
  client->input = NULL;
  client->offset = 0;
}

// Once a final reply is queued, trailing commands must not be executed. Consume
// their receive credit as well as their pbufs: lwIP resets tcp_close()
// otherwise, potentially purging the queued reply. This callback also drains
// refused_data.
static err_t control_drain(void *ctx,
                           struct tcp_pcb *pcb,
                           struct pbuf *packet,
                           err_t err) {
  (void)ctx;
  (void)err;
  if (packet) {
    tcp_recved(pcb, packet->tot_len);
    pbuf_free(packet);
  }
  return ERR_OK;
}

static void control_error(void *ctx, err_t err) {
  Client *client = ctx;
  ftp_event_socket(&client->ftp, FTP_SOCKET_CONTROL_ERROR, err, config->port);
  client->control = NULL;
  discard(client);
  ftp_control_lost(&client->ftp);
}

static err_t control_rx(void *ctx,
                        struct tcp_pcb *pcb,
                        struct pbuf *packet,
                        err_t err) {
  Client *client = ctx;
  (void)pcb;
  if (err) {
    ftp_event_socket(&client->ftp, FTP_SOCKET_CONTROL_ERROR, err, config->port);
    if (packet) {
      pbuf_free(packet);
    }
    ftp_control_lost(&client->ftp);
    return ERR_OK;
  }
  if (!packet) {
    ftp_event_socket(&client->ftp, FTP_SOCKET_CONTROL_FIN, 0, config->port);
    ftp_control_lost(&client->ftp);
    return ERR_OK;
  }
  if (client->input) {
    return ERR_MEM;
  }
  client->input = packet;
  client->offset = 0;
  return ERR_OK;
}

static err_t control_accept(void *ctx, struct tcp_pcb *pcb, err_t err) {
  (void)ctx;
  if (!pcb) {
    return err ? err : ERR_ARG;
  }
  if (!err && active && !stopping) {
    for (unsigned i = 0; i < config->sessions; ++i) {
      Client *client = &clients[i];
      if (client->control || client->ftp.result.session ||
          client->ftp.storage_pending) {
        continue;
      }
      uint8_t peer[4];
      memcpy(peer, &ip_2_ip4(&pcb->remote_ip)->addr, 4);
      if (!ftp_accept_from(&client->ftp, sys_now(), peer)) {
        continue;
      }
      client->control = pcb;
      tcp_arg(pcb, client);
      tcp_recv(pcb, control_rx);
      tcp_err(pcb, control_error);
      tcp_nagle_disable(pcb);
      return ERR_OK;
    }
  }
  ftp_event_busy();
  static const char busy[] = "421 Session limit reached\r\n";
  if (err ||
      tcp_write(pcb, busy, sizeof(busy) - 1, TCP_WRITE_FLAG_COPY) != ERR_OK ||
      tcp_close(pcb) != ERR_OK) {
    tcp_abort(pcb);
    return ERR_ABRT;
  }
  return ERR_OK;
}

bool ftp_server_start(uint32_t now,
                      const FtpConfig *session_config,
                      const FtpIo *storage) {
  (void)now;
  if (active || !session_config || !storage || !session_config->sessions ||
      session_config->sessions > FTP_MAX_SESSIONS || !net_ip_result()->ready) {
    return false;
  }
  struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
  if (!pcb) {
    return false;
  }
  if (tcp_bind(pcb, IP_ANY_TYPE, session_config->port)) {
    tcp_abort(pcb);
    return false;
  }
  listener = tcp_listen(pcb);
  if (!listener) {
    tcp_abort(pcb);
    return false;
  }
  config = session_config;
  next_passive_port = session_config->first;
  memset(clients, 0, sizeof(clients));
  memset(&total, 0, sizeof(total));
  memset(&restart_totals, 0, sizeof(restart_totals));
  turn = 0;
  stopping = false;
  for (unsigned i = 0; i < session_config->sessions; ++i) {
    FtpIo io = storage[i];
    io.ctx = &clients[i];
    io.control = control_out;
    io.data = data_out;
    io.listen = passive;
    io.unlisten = unlisten;
    io.close_data = close_data;
    ftp_init(&clients[i].ftp, session_config, &io);
    memcpy(clients[i].ftp.address, net_ip_result()->lease, 4);
  }
  tcp_accept(listener, control_accept);
  active = true;
  total.running = true;
  net_ip_mdns_start(session_config->mdns_hostname, session_config->port);
  return true;
}

bool ftp_server_restart(uint32_t now,
                        const FtpConfig *settings,
                        const FtpIo *storage) {
  FtpResult previous = total;
  if (!ftp_server_start(now, settings, storage)) {
    return false;
  }
  restart_totals = previous;
  restart_totals.running = restart_totals.stopped = false;
  restart_totals.session = restart_totals.authenticated =
      restart_totals.transferring = false;
  return true;
}

void ftp_server_tick(uint32_t now) {
  if (!active) {
    return;
  }
  // Rotate first session for fair acquisition of the single SD request slot.
  for (unsigned n = 0; n < config->sessions; ++n) {
    Client *client = &clients[(turn + n) % config->sessions];
    ftp_tick(&client->ftp, now);
    if (client->control && client->input && !client->ftp.dead &&
        !client->ftp.closing) {
      uint8_t bytes[256];
      u16_t len = client->input->tot_len - client->offset;
      if (len > sizeof(bytes)) {
        len = sizeof(bytes);
      }
      pbuf_copy_partial(client->input, bytes, len, client->offset);
      size_t used = ftp_feed(&client->ftp, bytes, len);
      // PASS fragments and packet buffers are not retained beyond consumption.
      volatile uint8_t *wipe = bytes;
      for (unsigned k = 0; k < sizeof(bytes); ++k) {
        wipe[k] = 0;
      }
      if (used) {
        client->offset += (u16_t)used;
        tcp_recved(client->control, (u16_t)used);
      }
      if (client->offset == client->input->tot_len) {
        discard(client);
      }
    }
    if (client->data && client->upload_count) {
      if (client->ftp.result.transferring && !client->ftp.uploading) {
        ftp_data_lost(&client->ftp);
      } else {
        size_t len = sizeof(client->upload_buffer) - client->upload_head;
        if (len > client->upload_count) {
          len = client->upload_count;
        }
        size_t used = ftp_upload_receive(
            &client->ftp, client->upload_buffer + client->upload_head, len);
        // receive may abort/clear the socket on an oversized upload.
        if (client->data) {
          client->upload_head = (uint16_t)((client->upload_head + used) %
                                           sizeof(client->upload_buffer));
          client->upload_count -= (uint16_t)used;
        }
      }
    }
    if (client->data) {
      size_t credit = ftp_upload_credit(&client->ftp);
      if (credit) {
        tcp_recved(client->data, (u16_t)credit);
      }
      // Defensive fallback for refused input: retry in application context as
      // soon as room exists, without requiring another packet or timer wakeup.
      if (client->data->refused_data &&
          client->upload_count < sizeof(client->upload_buffer)) {
        ++client->ftp.result.rx_retries;
        (void)tcp_process_refused_data(client->data);
      }
      if (client->data && client->upload_fin && !client->upload_count) {
        ftp_upload_eof(&client->ftp);
      }
    }
    if (client->control && ftp_session_done(&client->ftp)) {
      struct tcp_pcb *pcb = client->control;
      if (client->ftp.dead) {
        detach(pcb);
        tcp_abort(pcb);
        client->control = NULL;
        discard(client);
      } else {
        if (client->input) {
          tcp_recved(pcb, client->input->tot_len - client->offset);
          discard(client);
        }
        tcp_recv(pcb, control_drain);
        if (pcb->refused_data) {
          (void)tcp_process_refused_data(pcb);
        }
        // Callbacks must not retain this reusable slot after graceful close.
        detach(pcb);
        if (tcp_close(pcb) != ERR_OK) {
          tcp_abort(pcb);
        }
        client->control = NULL;
        discard(client);
      }
    }
    if (client->control) {
      tcp_output(client->control);
    }
    if (client->data) {
      tcp_output(client->data);
    }
  }
  turn = (turn + 1) % config->sessions;
}

static void purge(void) {
  struct tcp_pcb **lists[] = {&tcp_active_pcbs, &tcp_tw_pcbs, &tcp_bound_pcbs};
  for (unsigned i = 0; i < 3; ++i) {
    struct tcp_pcb *pcb = *lists[i];
    while (pcb) {
      struct tcp_pcb *next = pcb->next;
      if (pcb->local_port == config->port ||
          (pcb->local_port >= config->first &&
           pcb->local_port <= config->last)) {
        detach(pcb);
        tcp_abort(pcb);
      }
      pcb = next;
    }
  }
}

void ftp_server_stop(void) {
  if (!active || stopping) {
    return;
  }
  stopping = true;
  net_ip_mdns_stop();
  if (listener) {
    tcp_close(listener);
    listener = NULL;
  }
  for (unsigned i = 0; i < config->sessions; ++i) {
    Client *client = &clients[i];
    ftp_stop(&client->ftp);
    if (client->control) {
      detach(client->control);
      tcp_abort(client->control);
      client->control = NULL;
    }
    discard(client);
  }
  purge();
}

bool ftp_server_drained(void) {
  if (!active) {
    return true;
  }
  if (!stopping) {
    return false;
  }
  for (unsigned i = 0; i < config->sessions; ++i) {
    if (!clients[i].ftp.result.stopped) {
      return false;
    }
  }
  // Capture counters while the borrowed configuration is still alive. Once
  // drained, callers may release or replace it before reading diagnostics.
  (void)ftp_server_result();
  for (unsigned i = 0; i < config->sessions; ++i) {
    clients[i].ftp.config = NULL;
  }
  config = NULL;
  active = false;
  total.running = false;
  total.stopped = true;
  return true;
}

const FtpResult *ftp_server_result(void) {
  if (!active) {
    return &total;
  }
  FtpResult r = restart_totals;
  r.running = active && !stopping;
  r.stopped = total.stopped;
  if (config) {
    for (unsigned i = 0; i < config->sessions; ++i) {
      const FtpResult *s = &clients[i].ftp.result;
#define SUM(k) r.k += s->k
      SUM(sessions);
      SUM(logins);
      SUM(login_failures);
      SUM(commands);
      SUM(malformed);
      SUM(transfers);
      SUM(aborts);
      SUM(fs_errors);
      SUM(io_errors);
      SUM(file_read);
      SUM(queued);
      SUM(acked);
      SUM(skipped_entries);
      SUM(received);
      SUM(written);
      SUM(prefix_copied);
      SUM(synced);
      SUM(uploads);
      SUM(retained_temps);
      SUM(rx_refused);
      SUM(rx_retries);
      SUM(write_jobs);
      SUM(write_ms);
#undef SUM
      if (s->rx_buffer_high > r.rx_buffer_high) {
        r.rx_buffer_high = s->rx_buffer_high;
      }
      if (s->max_fs_ms > r.max_fs_ms) {
        r.max_fs_ms = s->max_fs_ms;
      }
      r.session |= s->session;
      r.authenticated |= s->authenticated;
      r.transferring |= s->transferring;
    }
  }
  total = r;
  return &total;
}

bool ftp_server_client_view(unsigned slot, FtpClientView *view) {
  if (!view) {
    return false;
  }
  memset(view, 0, sizeof(*view));
  if (!active || !config || slot >= config->sessions ||
      !clients[slot].control) {
    return false;
  }
  const FtpSession *session = &clients[slot].ftp;
  view->session_id = session->event_session;
  memcpy(view->peer, session->peer, sizeof(view->peer));
  view->authenticated = session->result.authenticated;
  view->transferring = session->result.transferring;
  view->uploading = session->uploading;
  view->listing = session->transfer_kind == FTP_TRANSFER_LIST;
  view->cancelling = session->state == FTP_CLEANUP;
  view->finishing = session->uploading && session->upload_eof;
  if (view->transferring) {
    view->transfer_id = session->transfer_id;
    view->download_total = session->download_total;
  }
  view->bytes =
      session->uploading ? session->upload_received : session->transfer_acked;
  memcpy(view->path, session->path, sizeof(view->path));
  view->path[sizeof(view->path) - 1] = 0;
  return true;
}

bool ftp_server_disconnect(unsigned slot, uint64_t session_id) {
  if (!active || stopping || !config || slot >= config->sessions ||
      !session_id) {
    return false;
  }
  Client *client = &clients[slot];
  if (!client->control || client->ftp.event_session != session_id) {
    return false;
  }
  // A confirmation can outlive the client. Only touch the matching control
  // socket and follow the normal loss path so accepted SD jobs drain safely.
  detach(client->control);
  tcp_abort(client->control);
  client->control = NULL;
  discard(client);
  ftp_control_lost(&client->ftp);
  return true;
}

void ftp_server_credentials_changed(void) {
  // USER was checked against the previous username. It must not authorize a
  // PASS using the new password, even if the control socket stays connected.
  for (unsigned i = 0; i < FTP_MAX_SESSIONS; ++i) {
    clients[i].ftp.user_ok = false;
  }
}
