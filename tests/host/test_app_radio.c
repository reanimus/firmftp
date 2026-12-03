/* SPDX-License-Identifier: GPL-3.0-only */
// Test the production orchestration with scripted radio/session boundaries.
// Protocol and crypto behavior are tested separately against their real cores;
// these fakes expose call order, owner identity and teardown/retry decisions.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "app_radio.h"
#include "net_ip.h"
#include "platform.h"

static RadioTransport transport;
static RadioFirmware firmware;
static WifiSession connection;
static WifiAuth authentication;
static AppNetwork network;
static AppLifecycle lifecycle;
static AppRadioState state;
static EventLog log_sink;
static FtpConfig native_ftp_config;
static FtpIo storage;
static FtpResult ftp_result;
static NetIpResult ip_result;
static AppRadio app = {.transport = &transport,
                       .firmware = &firmware,
                       .connection = &connection,
                       .authentication = &authentication,
                       .network = &network,
                       .lifecycle = &lifecycle,
                       .state = &state};
static unsigned bootstraps, rescans, sessions, waits, reloads, records;
static unsigned clears, clocks, widths, service_starts, selections,
    observations;
static unsigned auth_clears, tcp_stops;
static unsigned trace_failures;
static bool paused, cancelled, wait_ok, reload_ok, owners_clean, auth_ok;
static bool seed_ok, service_ok, memory_mode, saved_mode;
static SdioError clock_error, width_error;
static RadioError boot_error, rescan_error;
static WifiSessionError session_error[2];
static RadioError session_transport;
static uint32_t ticks;
static const uint8_t mac[6] = {2, 1, 2, 3, 4, 5};

#if FIRMFTP_RADIO_TRACE
void radio_trace_failure(RadioTransport *owner, unsigned error) {
  assert(owner == &transport && error == RADIO_WMI_COMMAND_ERROR);
  ++trace_failures;
}
#endif

static bool zero(const void *data, size_t size) {
  const uint8_t *bytes = data;
  for (size_t i = 0; i < size; ++i) {
    if (bytes[i]) {
      return false;
    }
  }
  return true;
}
void wifi_secret_clear(void *data, size_t size) {
  memset(data, 0, size);
}
uint32_t platform_ticks(void) {
  return ++ticks;
}
uint32_t platform_ticks_per_ms(void) {
  return 1;
}
void log_native_pause(void) {
  paused = true;
}
void log_native_resume(void) {
  paused = false;
}
void event_log(EventLog *log,
               LogLevel level,
               const char *source,
               const char *format,
               ...) {
  assert(log == &log_sink && level == LOG_INFO && !strcmp(source, "network"));
  assert(!strcmp(format, "Connecting with %s"));
}
bool ftp_native_memory(void) {
  return memory_mode;
}
const FtpConfig *ftp_native_config(void) {
  return &native_ftp_config;
}
const FtpIo *ftp_native_storage(unsigned index) {
  assert(index == 0);
  return &storage;
}
void ftp_native_clear_credentials(void) {
  ++clears;
}
void tcp_diag_stop(void) {
  ++tcp_stops;
}
void wifi_auth_clear(WifiAuth *auth) {
  assert(auth == &authentication);
  ++auth_clears;
  memset(auth, 0, sizeof(*auth));
}
bool wifi_auth_from_credentials(WifiAuth *auth,
                                const WifiConfig *config,
                                const WifiAuthMaterial *material) {
  assert(auth == &authentication && config == &network.wifi);
  assert(material == &network.material && material->nonce[0] == 0x5a);
  auth->result.initialized = auth_ok;
  return auth_ok;
}
bool net_tcp_seed(const uint8_t pmk[32], const uint8_t nonce[32]) {
  assert(pmk == network.material.pmk && nonce == network.material.nonce);
  return seed_ok;
}
bool net_ip_seed_from_entropy(const uint8_t entropy[32], uint32_t *seed) {
  assert(entropy == network.material.nonce && seed == &connection.ip_seed);
  *seed = 42;
  return true;
}
void wifi_prepare(WifiSession *session, const WifiConfig *config) {
  assert(session == &connection && config == &network.wifi);
  memset(session, 0, sizeof(*session));
  session->config = config;
}
const RadioProfile *radio_profile(void) {
  static RadioProfile profile;
  return &profile;
}
static void observe_scan(WifiSession *session,
                         const uint8_t *packet,
                         size_t size) {
  assert(session == &connection && size == 1 && packet[0] == 0x7e);
  ++observations;
  session->result.bss_matches = 1;
}
void saved_networks_observe(SavedNetworks *saved,
                            WifiSession *session,
                            const uint8_t *packet,
                            size_t size) {
  assert(saved == &network.saved);
  observe_scan(session, packet, size);
  saved->selected = 0;
}
void wifi_observe_scan(void *ctx, const uint8_t *packet, size_t size) {
  observe_scan(ctx, packet, size);
}
const RadioScanPlan *app_network_scan_plan(AppNetwork *owner) {
  assert(owner == &network);
  owner->scan_plan.count = 1;
  owner->scan_plan.networks[0] = &owner->wifi;
  return &owner->scan_plan;
}
void app_network_log_scan(const AppNetwork *owner,
                          EventLog *log,
                          RadioError result) {
  assert(owner == &network && log == &log_sink);
  assert(result == transport.result.error);
}
bool app_network_select(AppNetwork *owner,
                        const SavedNetwork *selected,
                        const AppNetworkHooks *hooks) {
  assert(paused && owner == &network && selected == &network.saved.networks[0]);
  assert(hooks->log == &log_sink);
  ++selections;
  memset(&owner->material, 0x5a, sizeof(owner->material));
  if (cancelled) {
    owner->credentials.error = WIFI_CREDENTIAL_CANCELLED;
    memset(&owner->material, 0, sizeof(owner->material));
    return false;
  }
  return true;
}
void saved_networks_result(SavedNetworks *saved,
                           WifiSessionError error,
                           bool served) {
  assert(saved == &network.saved && records &&
         error == connection.result.error);
  assert(served == lifecycle.current.served);
  saved->failure_order[0] = 1;
}
void app_network_forget_saved(AppNetwork *owner) {
  assert(owner == &network);
  memset(&owner->saved, 0, sizeof(owner->saved));
  owner->saved_loaded = false;
}
static void notify_radio(RadioStage stage) {
  assert(stage == RADIO_SCAN);
}
static void notify_session(WifiSessionStage stage) {
  assert(stage == FTP_SERVING);
}
static void progress(const char *name, uint32_t code) {
  assert(code == 0);
  assert(!strcmp(name, "RADIO RESCAN"));
}
static bool cancel(void) {
  return cancelled;
}
static uint64_t now_ms(void) {
  return ++ticks;
}
static bool record(void) {
  assert(paused);
  ++records;
  const AppAttemptOutcome outcome = {.ended_ms = now_ms(),
                                     .boot = transport.result.error,
                                     .session = connection.result.error,
                                     .ftp = &ftp_result,
                                     .ip = &ip_result,
                                     .storage_safe = owners_clean};
  return app_lifecycle_record(&lifecycle, &outcome)->clean;
}
static bool wait_retry(RecoveryStep next, uint32_t *wait_ms) {
  assert(paused && records && next.action == RECOVERY_RESCAN);
  assert(next.wait_ms == 1000 || next.wait_ms == 60000);
  ++waits;
  *wait_ms = next.wait_ms + 3;
  return wait_ok;
}
static bool reload(void) {
  assert(paused && waits && !state.connection_attempted);
  assert(lifecycle.current.kind == RECOVERY_RESCAN);
  ++reloads;
  memset(&network.material, 0x5a, sizeof(network.material));
  return reload_ok;
}
static AppRadioHooks hooks = {.network = {.log = &log_sink,
                                          .stage = progress,
                                          .stage_error = progress,
                                          .cancel = cancel},
                              .radio_stage = notify_radio,
                              .session_stage = notify_session,
                              .record_attempt = record,
                              .retry_wait = wait_retry,
                              .reload_settings = reload,
                              .now_ms = now_ms};
static SdioError data_clock(void *ctx) {
  assert(ctx == &state);
  ++clocks;
  return clock_error;
}
static SdioError data_width(void *ctx) {
  assert(ctx == &state && clocks == 1);
  ++widths;
  return width_error;
}
static const SdioLink link = {
    .ctx = &state, .data_clock = data_clock, .data_width = data_width};
static const SdioResult probe = {0};
RadioError radio_run_observed(RadioTransport *owner,
                              const SdioLink *io,
                              const SdioResult *result,
                              const RadioProfile *profile,
                              const RadioFirmware *image,
                              const WifiConfig *config,
                              void (*notify)(RadioStage),
                              void (*observe)(void *, const uint8_t *, size_t),
                              void *ctx,
                              const RadioScanPlan *plan) {
  assert(owner == &transport && io == &link && result == &probe);
  assert(profile == radio_profile() && image == &firmware);
  assert(config == &network.wifi);
  assert(state.bootstrap_attempted && !state.pending_restart.action);
  assert(plan == &network.scan_plan && plan->count == 1);
  ++bootstraps;
  owner->observe = observe;
  owner->observe_ctx = ctx;
  memcpy(connection.mac, mac, sizeof(mac));
  connection.result.mac_seen = connection.result.profile_known = true;
  notify(RADIO_SCAN);
  const uint8_t packet = 0x7e;
  observe(ctx, &packet, 1);
  transport.result.control_endpoint = 1;
  transport.result.endpoints[2].service = 0x104;
  transport.result.endpoints[3].service = 0x101;
  memset(transport.rx, 0xa5, sizeof(transport.rx));
  memset(transport.tx, 0xa5, sizeof(transport.tx));
  memset(connection.ap_rsn, 0xa5, sizeof(connection.ap_rsn));
  memset(transport.result.aps[0].bssid, 0xa5, 6);
  return transport.result.error = boot_error;
}
bool radio_begin_service(RadioTransport *owner, uint32_t duration) {
  assert(owner == &transport && clocks == 1 && widths == 1);
  assert(duration == (memory_mode ? TCP_DIAG_SESSION_MS : 0));
  ++service_starts;
  return service_ok;
}
RadioError radio_rescan(RadioTransport *owner,
                        const WifiConfig *config,
                        void (*observe)(void *, const uint8_t *, size_t),
                        void *ctx,
                        const RadioScanPlan *plan) {
  assert(owner == &transport && config == &network.wifi);
  assert(!paused && waits == 1 && reloads == 1 && !state.connection_attempted);
  assert(connection.result.mac_seen && connection.result.profile_known);
  assert(!memcmp(connection.mac, mac, sizeof(mac)) &&
         !connection.result.selected);
  assert(plan == &network.scan_plan);
  ++rescans;
  owner->observe = observe;
  owner->observe_ctx = ctx;
  const uint8_t packet = 0x7e;
  observe(ctx, &packet, 1);
  return transport.result.error = rescan_error;
}
RadioError radio_control_try(RadioTransport *owner,
                             uint16_t command,
                             const uint8_t *data,
                             size_t size) {
  assert(owner == &transport && command == 0x42 && !data && !size);
  return RADIO_HTC_CREDITS;
}
RadioError radio_receive(RadioTransport *owner,
                         uint32_t timeout,
                         uint8_t *endpoint,
                         const uint8_t **data,
                         size_t *size) {
  assert(owner == &transport && timeout == 7);
  *endpoint = 1;
  *data = transport.rx;
  *size = 0;
  return RADIO_HTC_TIMEOUT;
}
RadioError radio_data_try(RadioTransport *owner,
                          uint8_t endpoint,
                          const uint8_t *data,
                          size_t size) {
  assert(owner == &transport && endpoint == 3 && data == transport.rx &&
         size == 1);
  return RADIO_OK;
}
WifiSessionError wifi_session_run(WifiSession *session,
                                  const WifiLink *live,
                                  void (*notify)(WifiSessionStage)) {
  assert(session == &connection && !paused && state.connection_attempted);
  assert(session->auth == &authentication);
  assert(zero(&network.material, sizeof(network.material)));
  assert(live->control_endpoint == 1 && live->tx_endpoint == 3);
  assert(live->data_endpoints == ((1u << 2) | (1u << 3)));
  assert(live->ticks_per_ms == 1 && live->ticks(live->ctx));
  assert(live->cancel(live->ctx) == cancelled);
  assert(live->command(live->ctx, 0x42, NULL, 0) == RADIO_HTC_CREDITS);
  const uint8_t *data;
  uint8_t endpoint;
  size_t size;
  assert(live->receive(live->ctx, 7, &endpoint, &data, &size) ==
         RADIO_HTC_TIMEOUT);
  assert(data == transport.rx && endpoint == 1 && !size);
  assert(live->transmit(live->ctx, 3, transport.rx, 1) == RADIO_OK);
  notify(FTP_SERVING);
  app_lifecycle_online(&lifecycle, now_ms());
  assert(sessions < 2);
  session->result.error = session_error[sessions++];
  session->result.transport_error = session_transport;
  // Mimic the real session's cleanup so the orchestrator must restore the
  // verified bootstrap identity before a same-firmware rescan.
  memset(session->mac, 0, sizeof(session->mac));
  wifi_auth_clear(session->auth);
  return session->result.error;
}
static void reset(void) {
  memset(&transport, 0, sizeof(transport));
  memset(&connection, 0, sizeof(connection));
  memset(&authentication, 0, sizeof(authentication));
  memset(&network, 0, sizeof(network));
  memset(&lifecycle, 0, sizeof(lifecycle));
  memset(&state, 0, sizeof(state));
  memset(&network.material, 0x5a, sizeof(network.material));
  network.saved_loaded = saved_mode;
  network.saved.count = 1;
  network.saved.networks[0].pmk[0] = 0x5a;
  network.settings.passphrase[0] = 0x5a;
  ftp_result.stopped = true;
  bootstraps = rescans = sessions = waits = reloads = records = clears = 0;
  clocks = widths = service_starts = selections = observations = 0;
  auth_clears = tcp_stops = 0;
  trace_failures = 0;
  paused = cancelled = memory_mode = false;
  wait_ok = reload_ok = owners_clean = auth_ok = seed_ok = service_ok = true;
  clock_error = width_error = SDIO_OK;
  boot_error = rescan_error = session_transport = RADIO_OK;
  session_error[0] = WIFI_DISCONNECTED;
  session_error[1] = WIFI_CANCELLED;
  app_lifecycle_begin(&lifecycle, now_ms(), RECOVERY_STOP, 0);
}
static void run(void) {
  app_radio_run(&app, &hooks, &link, &probe);
  assert(paused && clears == 1 && bootstraps == 1);
  assert(!transport.observe && !transport.observe_ctx);
  assert(zero(&network.material, sizeof(network.material)));
  assert(zero(&network.settings, sizeof(network.settings)));
  assert(zero(transport.rx, sizeof(transport.rx)));
  assert(zero(transport.tx, sizeof(transport.tx)));
  assert(zero(connection.mac, sizeof(connection.mac)));
  assert(zero(connection.ap_rsn, sizeof(connection.ap_rsn)));
  assert(zero(transport.result.aps[0].bssid, 6));
  if (state.pending_restart.action != RECOVERY_RESTART) {
    assert(!network.saved_loaded &&
           zero(&network.saved, sizeof(network.saved)));
  }
}
int main(void) {
  for (unsigned saved = 0; saved < 2; ++saved) {
    saved_mode = saved;
    reset();
    boot_error = rescan_error = saved ? RADIO_AP_UNCONFIGURED : RADIO_OK;
    run();
    assert(records == 2 && waits == 1 && reloads == 1 && rescans == 1);
    assert(sessions == 2 && selections == (saved ? 2u : 0u));
    assert(observations == 2 && lifecycle.current.wait_ms == 1003);

    reset();
    session_error[0] = WIFI_TRANSPORT;
    session_transport = RADIO_HTC_CREDITS;
    run();
    assert(state.pending_restart.action == RECOVERY_RESTART);
    assert(records == 1 && !waits && !reloads && !rescans);
    assert(network.saved_loaded == (saved != 0));
    assert(network.saved.networks[0].pmk[0] == 0x5a);

    reset();
    boot_error = RADIO_SCAN_TIMEOUT;
    run();
    assert(state.pending_restart.action == RECOVERY_RESTART);
    assert(!sessions && !clocks && !waits && records == 1);

    reset();
    owners_clean = false;
    run();
    assert(!state.pending_restart.action && !waits && records == 1);

    reset();
    cancelled = true;
    run();
    assert(!waits && !rescans && !state.pending_restart.action);
    if (saved) {
      assert(state.recovery_error == WIFI_CREDENTIAL_CANCELLED && !records);
    } else {
      assert(records == 1);
    }

    reset();
    wait_ok = false;
    run();
    assert(waits == 1 && !reloads && !rescans);
    reset();
    reload_ok = false;
    run();
    assert(waits == 1 && reloads == 1 && !rescans);
  }
  saved_mode = false;
  reset();
  boot_error = RADIO_AP_NOT_FOUND;
  session_error[0] = WIFI_CANCELLED;
  run();
  assert(service_starts == 1 && sessions == 1 && records == 2);
  reset();
  clock_error = SDIO_BAD_ARGUMENT;
  run();
  assert(!widths && !service_starts && !sessions && records == 1);
  reset();
  width_error = SDIO_BAD_ARGUMENT;
  run();
  assert(widths == 1 && !service_starts && !sessions);
  reset();
  service_ok = false;
  run();
  assert(transport.result.error == RADIO_ARGUMENT && !sessions);
  for (unsigned failure = 0; failure < 2; ++failure) {
    reset();
    auth_ok = failure != 0;
    seed_ok = failure == 0;
    run();
    assert(connection.result.error == WIFI_ARGUMENT && !sessions);
    assert(auth_clears == 1 && tcp_stops == 1 && !waits);
  }
  reset();
  session_error[0] = WIFI_TKIP_MIC_FAILURE;
  run();
  assert(waits == 1 && lifecycle.current.wait_ms == 60003);
  reset();
  session_error[0] = WIFI_WMI_ERROR;
  run();
  assert(sessions == 1 && records == 1 && !waits);
  assert(trace_failures == (FIRMFTP_RADIO_TRACE ? 1u : 0u));
  reset();
  memory_mode = true;
  run();
  assert(sessions == 1 && !waits && connection.tcp_probe);
  puts(
      "Application radio: callback routing, rescans/restart boundary, "
      "cancellation, ownership gates and erasure PASS");
}
