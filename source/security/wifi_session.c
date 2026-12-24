/* SPDX-License-Identifier: GPL-3.0-only */
#include "wifi_session.h"
#include "net_ip.h"
#include <string.h>

static void p16(uint8_t *p, uint16_t n) {
  p[0] = (uint8_t)n;
  p[1] = (uint8_t)(n >> 8);
}

static void p32(uint8_t *p, uint32_t n) {
  p16(p, (uint16_t)n);
  p16(p + 2, (uint16_t)(n >> 16));
}

static uint32_t now(WifiSession *connection) {
  uint32_t ticks = connection->link->ticks(connection->link->ctx);
  uint64_t delta = (uint32_t)(ticks - connection->last_tick) +
                   (uint64_t)connection->tick_remainder;
  connection->last_tick = ticks;
  connection->clock_ms += (uint32_t)(delta / connection->link->ticks_per_ms);
  connection->tick_remainder =
      (uint32_t)(delta % connection->link->ticks_per_ms);
  return ticks;
}

static uint32_t milliseconds(WifiSession *connection) {
  (void)now(connection);
  return connection->clock_ms;
}

static bool expired(WifiSession *connection,
                    uint32_t started,
                    uint32_t timeout_ms) {
  return (uint32_t)(now(connection) - started) >=
         timeout_ms * connection->link->ticks_per_ms;
}

static void stage(WifiSession *connection, WifiSessionStage next_stage) {
  connection->result.stage = next_stage;
  connection->result.stage_ticks[next_stage] =
      now(connection) - connection->started;
  if (connection->notify) {
    connection->notify(next_stage);
  }
}

static WifiSessionError service(WifiSession *connection) {
  if (connection->link->cancel(connection->link->ctx)) {
    return WIFI_CANCELLED;
  }
  wifi_auth_tick(connection->auth, milliseconds(connection));
  if (connection->auth && connection->auth->result.error) {
    return WIFI_AUTH_FAILED;
  }
  if (connection->group_servicing) {
    if (expired(connection, connection->group_started, 6000)) {
      return WIFI_GROUP_TIMEOUT;
    }
    // Keep lwIP timers and bounded RX callbacks live during credit waits.
    // IP TX stays queued until the ordered key transaction completes.
    uint32_t ms = milliseconds(connection);
    net_ip_tick(ms);
    if (connection->ftp_config) {
      ftp_server_tick(ms);
    }
    if (tcp_diag_result()->started && !tcp_diag_result()->stopped) {
      tcp_diag_tick(ms);
      if (tcp_diag_result()->error) {
        return TCP_DIAG_FAILED;
      }
    }
  }
  return !connection->ftp_config &&
                 expired(connection,
                         connection->started,
                         connection->tcp_probe
                             ? TCP_DIAG_SESSION_MS
                             : (connection->ip_enabled ? 35000 : 20000))
             ? WIFI_DEADLINE
             : WIFI_OK;
}

uint32_t wifi_stats_retry_ms(unsigned misses) {
  enum {
    kIntervalMs = 5000,
    kLongestPauseMs = 300000
  };
  uint32_t pause = kIntervalMs;
  for (unsigned i = 1; i < misses && pause < kLongestPauseMs; ++i) {
    pause *= 2;
  }
  return pause < kLongestPauseMs ? pause : kLongestPauseMs;
}

static void sample_target_stats(WifiSession *connection) {
  WifiTargetStats *stats = &connection->result.target_stats;
  if (!stats->enabled || stats->disabled || connection->group_servicing ||
      wifi_auth_action(connection->auth)) {
    return;
  }
  uint32_t ms = milliseconds(connection);
  if (stats->pending) {
    if ((int32_t)(ms - connection->stats_deadline_ms) >= 0) {
      // A missing reply is not proof that the target stopped answering: it
      // may be queued behind a long application stall. Retry after a pause
      // that grows with consecutive misses, and keep accepting this reply
      // until the next request replaces it. One lost reply must not end
      // signal reporting for the whole connection.
      ++stats->timeouts;
      if (stats->misses < UINT8_MAX) {
        ++stats->misses;
      }
      stats->pending = false;
      stats->overdue = true;
      connection->stats_next_ms = ms + wifi_stats_retry_ms(stats->misses);
    }
    return;
  }
  if ((int32_t)(ms - connection->stats_next_ms) < 0) {
    return;
  }
  // Native NWM GET_STATISTICS is command 0x10 with no body. One nonblocking
  // attempt per interval; no credit wait or recovery caused by telemetry.
  // Only a rejected command or an unsupported report layout disables
  // sampling for this connection attempt.
  connection->stats_next_ms = ms + wifi_stats_retry_ms(0);
  RadioError error =
      connection->link->command(connection->link->ctx, 0x10, NULL, 0);
  if (error) {
    ++stats->send_failures;
    return;
  }
  ++stats->requests;
  stats->pending = true;
  stats->overdue = false;
  connection->stats_deadline_ms = ms + 1000;
}

static WifiSessionError poll(WifiSession *connection) {
  WifiSessionError error = service(connection);
  if (error) {
    return error;
  }
  sample_target_stats(connection);
  uint8_t endpoint;
  const uint8_t *packet;
  size_t packet_bytes;
  // FTP storage completes independently on ARM9. A 20ms radio wait on each
  // iteration delayed every 1KiB read/queue step even when no RX was needed.
  uint32_t poll_budget_ms = connection->result.stage == FTP_SERVING ? 1 : 20;
  uint32_t started = now(connection);
  RadioError transport_error = connection->link->receive(
      connection->link->ctx, poll_budget_ms, &endpoint, &packet, &packet_bytes);
  uint32_t elapsed_ticks = now(connection) - started;
  ++connection->result.rx_polls;
  connection->result.rx_poll_ticks += elapsed_ticks;
  if (elapsed_ticks > connection->result.rx_poll_max_ticks) {
    connection->result.rx_poll_max_ticks = elapsed_ticks;
  }
  if (transport_error == RADIO_HTC_TIMEOUT) {
    ++connection->result.rx_poll_timeouts;
    return WIFI_OK;
  }
  if (transport_error) {
    connection->result.transport_error = transport_error;
    return transport_error == RADIO_CANCELLED ? WIFI_CANCELLED : WIFI_TRANSPORT;
  }
  if (!packet_bytes) {
    return WIFI_OK; /* Validated HTC credit-only frame. */
  }
  return endpoint == connection->link->control_endpoint
             ? wifi_decode_event(connection, packet, packet_bytes)
             : wifi_decode_data(connection, endpoint, packet, packet_bytes);
}

static WifiSessionError command(WifiSession *connection,
                                uint16_t command_id,
                                const uint8_t *payload,
                                size_t payload_bytes) {
  uint32_t start = now(connection);
  connection->result.last_command = command_id;
  connection->result.last_command_bytes = (uint16_t)payload_bytes;
  for (;;) {
    WifiSessionError error = service(connection);
    if (error) {
      return error;
    }
    RadioError transport_error = connection->link->command(
        connection->link->ctx, command_id, payload, payload_bytes);
    if (!transport_error) {
      return WIFI_OK;
    }
    if (transport_error != RADIO_HTC_CREDITS) {
      connection->result.transport_error = transport_error;
      return transport_error == RADIO_CANCELLED ? WIFI_CANCELLED
                                                : WIFI_TRANSPORT;
    }
    if (expired(connection, start, 1000)) {
      return WIFI_CREDIT_TIMEOUT;
    }
    error = poll(connection);
    if (error) {
      return error;
    }
  }
}

#define TRY(x)                 \
  do {                         \
    WifiSessionError e_ = (x); \
    if (e_)                    \
      return e_;               \
  } while (0)
static WifiSessionError transmit_frame(WifiSession *connection,
                                       const uint8_t *p,
                                       size_t n) {
  uint32_t start = now(connection);
  for (;;) {
    TRY(service(connection));
    RadioError e = connection->link->transmit(
        connection->link->ctx, connection->link->tx_endpoint, p, n);
    if (!e) {
      return WIFI_OK;
    }
    if (e != RADIO_HTC_CREDITS) {
      connection->result.transport_error = e;
      return e == RADIO_CANCELLED ? WIFI_CANCELLED : WIFI_TRANSPORT;
    }
    if (expired(connection, start, 1000)) {
      return WIFI_CREDIT_TIMEOUT;
    }
    TRY(poll(connection));
  }
}

static WifiSessionError synchronize(WifiSession *connection) {
  // Active Linux wmi_sync_point: BE traffic-class bit, followed by a SYNC
  // data message on that endpoint. Orders control/key changes with data.
  const uint8_t map = 1, sync[2] = {0, 2};
  TRY(command(connection, 4, &map, 1));
  TRY(transmit_frame(connection, sync, sizeof(sync)));
  ++connection->result.sync_submitted;
  return WIFI_OK;
}

static WifiSessionError drain_auth(WifiSession *connection) {
  const WifiAuthAction *action;
  while ((action = wifi_auth_action(connection->auth))) {
    TRY(service(connection));
    WifiSessionError e;
    if (action->kind == WIFI_ACTION_KEY) {
      // Native NWM's static WEP installer uses NO_SYNC. WPA key transitions
      // retain their barriers around data/EAPOL already in flight.
      bool synchronize_key = connection->config->security != WIFI_SECURITY_WEP;
      if (synchronize_key) {
        TRY(synchronize(connection));
      }
      uint8_t key[51];
      memcpy(key, action->data, sizeof(key));
      e = command(connection, 0x16, key, sizeof(key));
      wifi_secret_clear(key, sizeof(key));
      if (e) {
        return e;
      }
      if (synchronize_key) {
        TRY(synchronize(connection));
      }
      ++connection->result.keys_submitted;
    } else {
      uint8_t frame[24 + WIFI_AUTH_PACKET_MAX] = {0};
      size_t n = action->bytes;
      if (n > 512 || n < 4) {
        return WIFI_AUTH_FAILED;
      }
      memcpy(frame + 2, connection->bssid, 6);
      memcpy(frame + 8, connection->mac, 6);
      frame[14] = (uint8_t)((n + 8) >> 8);
      frame[15] = (uint8_t)(n + 8);
      memcpy(
          frame + 16, (const uint8_t[]){0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e}, 8);
      memcpy(frame + 24, action->data, n);
      e = transmit_frame(connection, frame, n + 24);
      wifi_secret_clear(frame, sizeof(frame));
      if (e) {
        return e;
      }
      ++connection->result.data_tx_frames;
      connection->result.data_tx_bytes += (uint32_t)n + 24;
    }
    wifi_auth_action_done(connection->auth);
    if (connection->auth->result.error) {
      return WIFI_AUTH_FAILED;
    }
  }
  return WIFI_OK;
}

static WifiSessionError create_data_stream(WifiSession *connection) {
  // CREATE_PSTREAM ends with user priority at byte 62. Native NWM and Calico
  // omit the C struct's final padding byte on the wire; see docs/RADIO.md.
  // WEP/Open need this stream too, despite having no EAPOL handshake.
  uint8_t stream[63] = {0};
  p32(stream + 8, 5000);
  stream[61] = 0xff;
  return command(connection, 5, stream, sizeof(stream));
}

static WifiSessionError authenticate(WifiSession *connection) {
  stage(connection, WIFI_AUTH_TX);
  TRY(create_data_stream(connection));
  uint32_t start = now(connection);
  stage(connection, WIFI_AUTH_WAIT);
  while (!wifi_auth_ready(connection->auth)) {
    if (expired(connection, start, 6000)) {
      return WIFI_AUTH_TIMEOUT;
    }
    TRY(drain_auth(connection));
    if (wifi_auth_ready(connection->auth)) {
      break;
    }
    TRY(poll(connection));
  }
  stage(connection, WIFI_AUTH_VERIFIED);
  return WIFI_OK;
}

static WifiSessionError service_auth(WifiSession *connection) {
  if (connection->tkip_mic_failure) {
    // Best effort MIC error report. Even a transport failure must preserve the
    // countermeasure result, so reconnect cannot bypass the mandatory hold.
    (void)drain_auth(connection);
    return WIFI_TKIP_MIC_FAILURE;
  }
  if (!wifi_auth_action(connection->auth)) {
    return connection->auth->result.error ? WIFI_AUTH_FAILED : WIFI_OK;
  }
  WifiSessionStage previous = connection->result.stage;
  connection->group_servicing = true;
  connection->group_started = now(connection);
  ++connection->result.group_updates;
  stage(connection, WIFI_GROUP_UPDATE);
  WifiSessionError e = drain_auth(connection);
  connection->result.group_last_ticks =
      now(connection) - connection->group_started;
  if (connection->result.group_last_ticks >
      connection->result.group_max_ticks) {
    connection->result.group_max_ticks = connection->result.group_last_ticks;
  }
  connection->group_servicing = false;
  if (!e) {
    connection->result.stage = previous;
    if (connection->notify) {
      connection->notify(previous);
    }
  }
  return e;
}

static WifiSessionError flush_ip(WifiSession *connection) {
  // Never called inside lwIP callbacks. At most four fixed queued packets.
  for (unsigned i = 0; i < NET_IP_TX_SLOTS; ++i) {
    if (wifi_auth_action(connection->auth)) {
      break;
    }
    size_t n;
    const uint8_t *p = net_ip_tx_peek(&n);
    if (!p) {
      break;
    }
    uint8_t wire[NET_ETH_MAX + 10];
    size_t bytes = sizeof(wire);
    if (!net_eth_to_nwm(p, n, wire, &bytes)) {
      return NET_IP_RESOURCE;
    }
    WifiSessionError e = transmit_frame(connection, wire, bytes);
    memset(wire, 0, sizeof(wire));
    if (e) {
      return e;
    }
    net_ip_tx_submitted();
  }
  return WIFI_OK;
}

static WifiSessionError ip_service(WifiSession *connection) {
  // Open association authorizes data, not a fictional installed WPA key.
  bool open = connection->config->security == WIFI_SECURITY_OPEN;
  if (open ? !connection->result.associated
           : !wifi_auth_ready(connection->auth)) {
    return WIFI_AUTH_FAILED;
  }
  stage(connection,
        connection->ip_config.manual ? WIFI_STATIC_IP_WAIT : WIFI_DHCP_WAIT);
  uint32_t start = now(connection);
  if (!net_ip_start(connection->mac,
                    connection->ip_seed,
                    milliseconds(connection),
                    &connection->ip_config)) {
    return NET_IP_INIT;
  }
  // The validated NWM statistics layout also provides beacon RSSI while idle.
  // Sampling is optional, skips key transactions and cannot stop the session.
  connection->result.target_stats.enabled = connection->result.profile_known;
  connection->stats_next_ms = milliseconds(connection);
  while (!net_ip_result()->ready) {
    if (net_ip_result()->address_conflict) {
      return NET_IP_CONFLICT;
    }
    if (expired(connection, start, 25000)) {
      return connection->ip_config.manual ? NET_IP_TIMEOUT : WIFI_DHCP_TIMEOUT;
    }
    TRY(service(connection));
    TRY(service_auth(connection));
    net_ip_tick(milliseconds(connection));
    TRY(flush_ip(connection));
    TRY(poll(connection));
  }
  stage(connection,
        connection->ip_config.manual ? WIFI_STATIC_IP_READY : WIFI_DHCP_BOUND);
  start = now(connection);
  if (connection->ftp_config) {
    uint8_t lease[4];
    memcpy(lease, net_ip_result()->lease, 4);
    if (!ftp_server_start(milliseconds(connection),
                          connection->ftp_config,
                          connection->ftp_storage)) {
      return TCP_DIAG_INIT_ERROR;
    }
    stage(connection, FTP_SERVING);
    for (;;) {
      TRY(service(connection));
      TRY(service_auth(connection));
      uint32_t ms = milliseconds(connection);
      net_ip_tick(ms);
      if (!net_ip_result()->ready || memcmp(lease, net_ip_result()->lease, 4)) {
        return net_ip_result()->address_conflict ? NET_IP_CONFLICT
                                                 : NET_IP_LOST;
      }
      ftp_server_tick(ms);
      TRY(flush_ip(connection));
      TRY(poll(connection));
    }
  }
  if (connection->tcp_probe) {
    uint8_t lease[4];
    memcpy(lease, net_ip_result()->lease, 4);
    if (!tcp_diag_start(milliseconds(connection))) {
      return TCP_DIAG_INIT_ERROR;
    }
    stage(connection, TCP_DIAG_WAIT);
    while (!tcp_diag_result()->done) {
      TRY(service(connection));
      TRY(service_auth(connection));
      uint32_t ms = milliseconds(connection);
      net_ip_tick(ms);
      if (!net_ip_result()->ready || memcmp(lease, net_ip_result()->lease, 4)) {
        return net_ip_result()->address_conflict ? NET_IP_CONFLICT
                                                 : NET_IP_LOST;
      }
      tcp_diag_tick(ms);
      if (tcp_diag_result()->error) {
        return TCP_DIAG_FAILED;
      }
      if (tcp_diag_result()->accepted &&
          connection->result.stage == TCP_DIAG_WAIT) {
        stage(connection, TCP_DIAG_RUN);
      }
      TRY(flush_ip(connection));
      TRY(poll(connection));
    }
    stage(connection, TCP_DIAG_DONE);
    return WIFI_OK;
  }
  while (!expired(connection, start, 2000)) {
    TRY(service_auth(connection));
    net_ip_tick(milliseconds(connection));
    if (!net_ip_result()->ready) {
      return net_ip_result()->address_conflict ? NET_IP_CONFLICT : NET_IP_LOST;
    }
    TRY(flush_ip(connection));
    TRY(poll(connection));
  }
  return WIFI_OK;
}

static WifiSessionError run(WifiSession *connection) {
  WifiSessionResult *connection_result = &connection->result;
  stage(connection, WIFI_SELECT);
  if (!connection_result->mac_seen) {
    return WIFI_MAC_MISSING;
  }
  if (!connection_result->profile_known) {
    return WIFI_UNSUPPORTED_PROFILE;
  }
  if (!connection_result->selected || !connection_result->security_compatible) {
    return connection_result->malformed_rsn ? WIFI_BAD_RSN
                                            : WIFI_NO_WPA2_AES_AP;
  }
  bool wep = connection->config->security == WIFI_SECURITY_WEP;
  bool open = connection->config->security == WIFI_SECURITY_OPEN;
  if (!wep && !open && connection->auth &&
      (!wifi_auth_set_ap(connection->auth,
                         connection->ap_rsn,
                         connection->ap_rsn_bytes,
                         connection->ap_rsnxe,
                         connection->ap_rsnxe_bytes))) {
    return WIFI_ARGUMENT;
  }
  stage(connection, WIFI_CONFIGURE);
  // One ar6014-nwm-11264 profile, observed in M3-001; never a variant sweep.
  // Sources/layouts and uncertainty: docs/M3-NETWORK.md.
  const uint8_t performance = 2, zero = 0;
  TRY(command(connection, 0x12, &performance, 1));
  // NWM APP-IE: u16 type, u16 length, IE, one spare byte. Explicitly clear
  // the previous IE for WEP/Open, including a saved-profile change during
  // recovery.
  uint8_t appie[29] = {3, 0};
  size_t ie_size = wifi_security_ie(connection->config->security, appie + 4);
  p16(appie + 2, (uint16_t)ie_size);
  TRY(command(connection, 0x3f, appie, ie_size + 5));
  if (wep || open) {
    // Retain the established best-effort stream before CONNECT/IP traffic.
    TRY(create_data_stream(connection));
    // Native NWM installs keys before CONNECT only for shared-key auth, which
    // needs them to encrypt its challenge. Open-system auth installs after
    // association instead; see docs/WEP-NATIVE-ORDER.md.
    if (wep && connection->config->wep_shared_auth) {
      TRY(drain_auth(connection));
    }
  }
  uint8_t ssid[35] = {0, 1, 0};
  ssid[2] = connection->config->ssid_length;
  memcpy(ssid + 3, connection->config->ssid, connection->config->ssid_length);
  TRY(command(connection, 0x0a, ssid, sizeof(ssid)));
  // Disable active discovery during association. CONNECT_PROFILE_MATCH_DONE
  // uses the already verified BSS, including one found by a directed probe.
  // Keep the established association tuple; background scanning stays off.
  uint8_t params[20] = {0};
  p16(params, 0xffff);
  p16(params + 2, 0xffff);
  p16(params + 4, 0xffff);
  p16(params + 8, 200);
  params[10] = 3;
  params[11] = 0x10;
  TRY(command(connection, 8, params, sizeof(params)));
  uint8_t channel[6] = {0, 0, 2, 1, 0, 0};
  p16(channel + 4, connection_result->selected_frequency);
  TRY(command(connection, 0x11, channel, sizeof(channel)));
  const uint8_t filter[8] = {1, 0, 0, 0, 0, 0, 0, 0};
  TRY(command(connection, 9, filter, sizeof(filter)));
  TRY(command(connection, 0x3d, &zero, 1));
  uint8_t connect[52] = {1, 1, 1, 4, 0, 4, 0, 0};
  // Retain NWM host-auth=1: WPA negotiation runs in the host supplicant.
  // Calico documents the same WEP/TKIP/AES cipher numbering and WEP lengths.
  // Calico's pinned Ar6kWmiCipherType_None is 1 (not zero).
  connect[3] = connect[5] = open  ? 1
                            : wep ? 2
                            : wifi_security_tkip(connection->config->security)
                                ? 3
                                : 4;
  if (wep) {
    connect[1] = connection->config->wep_shared_auth ? 2 : 1;
    connect[4] = connect[6] = connection->config->wep_key_size;
  }
  connect[7] = connection->config->ssid_length;
  memcpy(
      connect + 8, connection->config->ssid, connection->config->ssid_length);
  p16(connect + 40, connection_result->selected_frequency);
  memcpy(connect + 42, connection->bssid, 6);
  connect[48] = 8;
  stage(connection, WIFI_ASSOC_WAIT);
  uint32_t start = now(connection);
  TRY(command(connection, 1, connect, sizeof(connect)));
  while (!connection_result->associated) {
    if (expired(connection, start, 10000)) {
      return WIFI_ASSOC_TIMEOUT;
    }
    TRY(poll(connection));
  }
  if (wep && !connection->config->wep_shared_auth) {
    // Match NWM's open-system CONNECT-event path. Do not start IP until the
    // configured static key has been submitted successfully.
    stage(connection, WIFI_KEY_INSTALL);
    TRY(drain_auth(connection));
  }
  if (!wep && !open) {
    stage(connection, WIFI_EAPOL_WAIT);
    start = now(connection);
    while (!connection_result->eapol_m1) {
      if (expired(connection, start, 6000)) {
        return WIFI_EAPOL_TIMEOUT;
      }
      TRY(poll(connection));
    }
    stage(connection, WIFI_EAPOL_OBSERVED);
    if (connection->auth) {
      TRY(authenticate(connection));
    }
  }
  if (connection->ip_enabled) {
    TRY(ip_service(connection));
  }
  net_ip_stop();
  stage(connection, WIFI_DISCONNECT);
  TRY(command(connection, 3, NULL, 0));
  connection_result->disconnect_submitted = true;
  return WIFI_OK; /* SDIO caller now resets radio and checks SD. */
}

WifiSessionError wifi_session_run(WifiSession *connection,
                                  const WifiLink *link,
                                  void (*notify)(WifiSessionStage)) {
  if (!connection) {
    return WIFI_ARGUMENT;
  }
  if (!connection->config ||
      (unsigned)connection->config->security >= WIFI_SECURITY_COUNT ||
      (connection->auth &&
       connection->auth->security != connection->config->security) ||
      (connection->config->security == WIFI_SECURITY_OPEN &&
       !connection->auth) ||
      (connection->config->security == WIFI_SECURITY_WEP &&
       (!connection->auth || connection->config->wep_key_index > 3 ||
        (connection->config->wep_key_size != 5 &&
         connection->config->wep_key_size != 13 &&
         connection->config->wep_key_size != 16))) ||
      !connection->config->ssid_length ||
      connection->config->ssid_length > 32 || !link || !link->ticks ||
      !link->cancel || !link->receive || !link->command ||
      !link->ticks_per_ms ||
      link->ticks_per_ms > UINT32_MAX / (2u * TCP_DIAG_SESSION_MS) ||
      ((connection->tcp_probe || connection->ftp_config) &&
       !connection->ip_enabled) ||
      (connection->ftp_config &&
       (connection->tcp_probe || !connection->ftp_storage)) ||
      !link->control_endpoint || link->control_endpoint >= RADIO_ENDPOINTS ||
      !link->data_endpoints || (link->data_endpoints & 1u) ||
      (link->data_endpoints & (1u << link->control_endpoint)) ||
      (connection->auth &&
       (!connection->auth->result.initialized || !link->transmit ||
        !link->tx_endpoint || link->tx_endpoint >= RADIO_ENDPOINTS ||
        !(link->data_endpoints & (1u << link->tx_endpoint))))) {
    net_ip_stop();
    wifi_auth_clear(connection->auth);
    return connection->result.error = WIFI_ARGUMENT;
  }
  connection->link = link;
  connection->notify = notify;
  connection->last_tick = connection->started = link->ticks(link->ctx);
  connection->clock_ms = connection->tick_remainder = 0;
  WifiSessionError e = run(connection);
  if (connection->tkip_mic_failure && e != WIFI_CANCELLED) {
    e = WIFI_TKIP_MIC_FAILURE;
  }
  connection->result.elapsed_ticks = now(connection) - connection->started;
  connection->result.error = e;
  ftp_server_stop();
  // Close data/control sockets immediately, then drain the one in-flight SD
  // job and release handles before the caller performs its SD recheck/log.
  while (!ftp_server_drained()) {
    (void)link->cancel(link->ctx); /* UI heartbeat still runs during cleanup. */
    ftp_server_tick(milliseconds(connection));
  }
  net_ip_stop(); /* Link loss, timeout and cancellation invalidate all IP state.
                  */
  wifi_auth_clear(connection->auth);
  memset(connection->mac, 0, sizeof(connection->mac));
  memset(connection->bssid, 0, sizeof(connection->bssid));
  connection->link = NULL;
  connection->notify = NULL;
  return e;
}

const char *wifi_error_name(WifiSessionError e) {
  static const char *const names[] = {"OK",
                                      "ARGUMENT",
                                      "NO_COMPATIBLE_AP",
                                      "BAD_RSN",
                                      "MAC_MISSING",
                                      "CANCELLED",
                                      "DEADLINE",
                                      "TRANSPORT",
                                      "CREDIT_TIMEOUT",
                                      "WMI_ERROR",
                                      "EVENT_FORMAT",
                                      "ASSOC_TIMEOUT",
                                      "DISCONNECTED",
                                      "ASSOC_MISMATCH",
                                      "DATA_FORMAT",
                                      "EAPOL_FORMAT",
                                      "EAPOL_TIMEOUT",
                                      "UNSUPPORTED_PROFILE",
                                      "AUTH_FAILED",
                                      "AUTH_TIMEOUT",
                                      "IP_INIT",
                                      "DHCP_TIMEOUT",
                                      "IP_LOST",
                                      "IP_RESOURCE",
                                      "TCP_INIT",
                                      "TCP_FAILED",
                                      "GROUP_TIMEOUT",
                                      "UNEXPECTED_AUTH",
                                      "IP_CONFLICT",
                                      "IP_TIMEOUT",
                                      "TKIP_MIC_FAILURE"};
  return (unsigned)e < sizeof(names) / sizeof(*names) ? names[e] : "UNKNOWN";
}

const char *wifi_stage_name(WifiSessionStage s) {
  static const char *const names[] = {
      "AP SELECT",       "ASSOC CONFIG",     "ASSOC WAIT",
      "EAPOL WAIT",      "EAPOL OBSERVED",   "DISCONNECT",
      "EAPOL M2 TX",     "EAPOL M3 WAIT",    "WPA KEYS VERIFIED",
      "EAPOL M4 TX",     "KEY INSTALL",      "DHCP WAIT",
      "DHCP BOUND",      "TCP CLIENT WAIT",  "TCP STREAM RUN",
      "TCP STREAM DONE", "GROUP KEY UPDATE", "FTP SERVING",
      "STATIC IP CHECK", "STATIC IP READY"};
  return (unsigned)s < WIFI_STAGE_COUNT ? names[s] : "UNKNOWN";
}
