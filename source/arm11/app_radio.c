/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_radio.h"
#include "log_native.h"
#include "platform.h"
#include "net_ip.h"
#include <string.h>

// Borrowed through synchronous bootstrap/scan/session calls only. Session
// teardown clears its link/notify pointers before this call's frame expires.
typedef struct {
  const AppRadio *app;
  const AppRadioHooks *hooks;
} RadioRun;

static RadioError wifi_control(void *ctx,
                               uint16_t id,
                               const uint8_t *p,
                               size_t n) {
  return radio_control_try(((RadioRun *)ctx)->app->transport, id, p, n);
}

static RadioError wifi_receive(
    void *ctx, uint32_t timeout, uint8_t *ep, const uint8_t **p, size_t *n) {
  return radio_receive(((RadioRun *)ctx)->app->transport, timeout, ep, p, n);
}

static RadioError wifi_transmit(void *ctx,
                                uint8_t ep,
                                const uint8_t *p,
                                size_t n) {
  return radio_data_try(((RadioRun *)ctx)->app->transport, ep, p, n);
}

static uint32_t wifi_ticks(void *ctx) {
  (void)ctx;
  return platform_ticks();
}

static bool wifi_cancel(void *ctx) {
  return ((RadioRun *)ctx)->hooks->network.cancel();
}

static void observe_networks(void *ctx, const uint8_t *packet, size_t size) {
  const AppRadio *app = ((RadioRun *)ctx)->app;
  if (app->network->saved_loaded) {
    saved_networks_observe(&app->network->saved, app->connection, packet, size);
  } else {
    wifi_observe_scan(app->connection, packet, size);
  }
}

// Consume per-attempt material once. No caller may use it after this handoff,
// whether initialization succeeds or fails; cached saved profiles are separate.
bool app_radio_authenticate(const AppRadio *app) {
  WifiSession *connection = app->connection;
  WifiAuth *authentication = app->authentication;
  AppNetwork *network = app->network;
  connection->auth = authentication;
  bool initialized =
      wifi_auth_from_credentials(
          authentication, &network->wifi, &network->material) &&
      net_tcp_seed(network->material.pmk, network->material.nonce) &&
      net_ip_seed_from_entropy(network->material.nonce, &connection->ip_seed);
  connection->ip_enabled = true;
  connection->ip_config = network->settings.ip;
  connection->tcp_probe = ftp_native_memory();
  if (!connection->tcp_probe) {
    connection->ftp_config = ftp_native_config();
    connection->ftp_storage = ftp_native_storage(0);
  }

  wifi_secret_clear(&network->material, sizeof(network->material));
  return initialized;
}

void app_radio_run(const AppRadio *app,
                   const AppRadioHooks *hooks,
                   const SdioLink *link,
                   const SdioResult *probe_result) {
  RadioRun run = {app, hooks};
  RadioTransport *transport = app->transport;
  WifiSession *connection = app->connection;
  WifiAuth *authentication = app->authentication;
  AppNetwork *network = app->network;
  AppLifecycle *lifecycle = app->lifecycle;
  AppRadioState *state = app->state;

  state->bootstrap_attempted = true;
  state->pending_restart = (RecoveryStep){0};
  wifi_prepare(connection, &network->wifi);
  RadioError scan_error = radio_run_observed(transport,
                                             link,
                                             probe_result,
                                             radio_profile(),
                                             app->firmware,
                                             &network->wifi,
                                             hooks->radio_stage,
                                             observe_networks,
                                             &run,
                                             app_network_scan_plan(network));
  // A wildcard transport scan has no single target SSID. The profile observer
  // supplies the selection; retain transport errors for incomplete scans.
  if (network->saved_loaded && scan_error == RADIO_AP_UNCONFIGURED) {
    scan_error = transport->result.error = RADIO_OK;
  }
  uint8_t radio_mac[6];
  memcpy(radio_mac, connection->mac, 6);
  bool identity_known =
      connection->result.mac_seen && connection->result.profile_known;
  bool scan_complete = scan_error == RADIO_OK ||
                       scan_error == RADIO_NO_NETWORKS ||
                       scan_error == RADIO_AP_NOT_FOUND;
  if (scan_complete) {
    if (link->data_clock(link->ctx) != SDIO_OK ||
        link->data_width(link->ctx) != SDIO_OK) {
      scan_error = transport->result.error = RADIO_IO;
    } else if (!radio_begin_service(
                   transport, ftp_native_memory() ? TCP_DIAG_SESSION_MS : 0)) {
      scan_error = transport->result.error = RADIO_ARGUMENT;
    }
  }
  for (;;) {
    app_network_log_scan(network, hooks->network.log, scan_error);
    if (!scan_error && network->saved_loaded) {
      log_native_pause();
      transport->result.target_count = connection->result.bss_matches;
      if (network->saved.selected >= network->saved.count) {
        scan_error = transport->result.error = RADIO_AP_NOT_FOUND;
      } else {
        if (!app_network_select(
                network,
                &network->saved.networks[network->saved.selected],
                &hooks->network)) {
          state->recovery_error = network->credentials.error;
          break;
        }
      }
    }
    if (!scan_error) {
      state->connection_attempted = true;
      uint8_t data_endpoints = 0, tx_endpoint = 0;
      for (unsigned i = 1; i < RADIO_ENDPOINTS; ++i) {
        if (transport->result.endpoints[i].service >= 0x101 &&
            transport->result.endpoints[i].service <= 0x104) {
          data_endpoints |= (uint8_t)(1u << i);
        }
        if (transport->result.endpoints[i].service == 0x101) {
          tx_endpoint = (uint8_t)i;
        }
      }
      const WifiLink live = {
          .ctx = &run,
          .command = wifi_control,
          .receive = wifi_receive,
          .ticks = wifi_ticks,
          .cancel = wifi_cancel,
          .ticks_per_ms = platform_ticks_per_ms(),
          .control_endpoint = transport->result.control_endpoint,
          .data_endpoints = data_endpoints,
          .transmit = wifi_transmit,
          .tx_endpoint = tx_endpoint,
      };
      bool initialized = app_radio_authenticate(app);
      if (initialized) {
        event_log(hooks->network.log,
                  LOG_INFO,
                  "network",
                  "Connecting with %s",
                  wifi_security_name(network->wifi.security));
        log_native_resume();
        (void)wifi_session_run(connection, &live, hooks->session_stage);
        if (connection->result.error == WIFI_WMI_ERROR) {
          radio_trace_failure(transport, RADIO_WMI_COMMAND_ERROR);
        }
        log_native_pause();
      } else {
        connection->result.error = WIFI_ARGUMENT;
        tcp_diag_stop();
        wifi_auth_clear(authentication);
      }
    }
    log_native_pause();
    (void)hooks->record_attempt();
    if (network->saved_loaded && !ftp_native_memory()) {
      saved_networks_result(
          &network->saved, connection->result.error, lifecycle->current.served);
    }
    if (ftp_native_memory() || hooks->network.cancel()) {
      break;
    }
    RecoveryStep next =
        app_lifecycle_next(lifecycle, connection->result.transport_error);
    if (next.action == RECOVERY_STOP) {
      break;
    }
    if (next.action == RECOVERY_RESTART) {
      state->pending_restart = next;
      break;
    }
    uint32_t wait_ms;
    if (!hooks->retry_wait(next, &wait_ms)) {
      break;
    }
    app_lifecycle_begin(lifecycle, hooks->now_ms(), RECOVERY_RESCAN, wait_ms);
    state->connection_attempted = false;
    if (!hooks->reload_settings()) {
      break;
    }
    wifi_prepare(connection, &network->wifi);
    // Same live firmware: READY is not re-emitted. Retain only its verified
    // device identity; fresh scan must select/validate the AP again.
    memcpy(connection->mac, radio_mac, 6);
    connection->result.mac_seen = identity_known;
    connection->result.profile_known = identity_known;
    hooks->network.stage("RADIO RESCAN", 0);
    log_native_resume();
    scan_error = radio_rescan(transport,
                              &network->wifi,
                              observe_networks,
                              &run,
                              app_network_scan_plan(network));
    if (network->saved_loaded && scan_error == RADIO_AP_UNCONFIGURED) {
      scan_error = transport->result.error = RADIO_OK;
    }
  }
  // The transport retains its observer between receives. It must not retain
  // this call's borrowed RadioRun after the synchronous owner returns.
  transport->observe = NULL;
  transport->observe_ctx = NULL;
  wifi_secret_clear(radio_mac, sizeof(radio_mac));
  wifi_secret_clear(&network->material, sizeof(network->material));
  ftp_native_clear_credentials();
  wifi_secret_clear(&network->settings, sizeof(network->settings));
  // Keep the private cache and failure order through a clean radio restart.
  // The outer owner still erases them on terminal exit or explicit override.
  if (state->pending_restart.action != RECOVERY_RESTART) {
    app_network_forget_saved(network);
  }
  wifi_secret_clear(transport->rx, sizeof(transport->rx));
  wifi_secret_clear(transport->tx, sizeof(transport->tx));
  wifi_secret_clear(connection->mac, sizeof(connection->mac));
  wifi_secret_clear(connection->bssid, sizeof(connection->bssid));
  wifi_secret_clear(connection->ap_rsn, sizeof(connection->ap_rsn));
  wifi_secret_clear(connection->ap_rsnxe, sizeof(connection->ap_rsnxe));
  for (unsigned i = 0; i < RADIO_AP_MAX; ++i) {
    wifi_secret_clear(transport->result.aps[i].bssid, 6);
  }
}
