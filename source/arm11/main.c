#include "ff_wpa_port.h"

/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "types.h"
#include "fs.h"
#include "drivers/gfx.h"
#include "drivers/pxi.h"
#include "drivers/cache.h"
#include "arm11/console.h"
#include "arm11/fmt.h"
#include "arm11/drivers/mcu.h"
#include "arm11/drivers/hid.h"
#include "arm11/drivers/i2c.h"
#include "arm11/drivers/mcu_regmap.h"
#include "legacy_config.h"
#include "log_native.h"
#include "platform.h"
#include "sdio.h"
#include "radio.h"
#include "nwm.h"
#include "wifi_session.h"
#include "wifi_credentials.h"
#include "net_ip.h"
#include "ftp.h"
#include "ftp_memory.h"
#include "firmftp_config.h"
#include "saved_networks.h"
#include "clock_native.h"
#include "recovery.h"
#include "service_log.h"
#include "build_id.h"

enum {
  E_CONFIG = 200,
  E_ROOT = 202,
  E_SHORT_IO,
  E_AP_TEST = 205,
  E_STORAGE_BUSY = 206
};

static Recovery recovery;
static bool attempt_served;
typedef struct {
  uint64_t started;
  uint64_t ended;
  uint64_t ready;
  uint32_t wait_ms;
  RecoveryAction kind;
  SdioError radio;
  RadioError boot;
  WifiSessionError session;
  bool served;
  bool clean;
  FtpResult ftp;
  uint32_t mem_high;
  uint32_t pbuf_high;
  uint32_t tcp_high;
  uint32_t segments_high;
  uint32_t auth_high;
} Attempt;

static FTP_WORK Attempt attempts[RECOVERY_RECORDS];
static uint64_t attempt_started;
static uint64_t attempt_ready;
static uint32_t attempt_wait_ms;
static RecoveryAction attempt_kind;
static RecoveryStep pending_restart;
static uint64_t attempt_count;
static unsigned attempt_kept;
static uint64_t total_uploads;
static uint64_t total_transfers;
static uint64_t total_written;
static uint64_t total_synced;
static uint64_t total_acked;
static uint32_t recovery_error;
static bool stop_requested;
static bool stop_notice;
// Large application state shares the existing boot-cleared FCRAM arena.
// No access precedes ftp_native_workspace_init; reconnect never clears it.
static FTP_WORK WifiConfig wifi_config;
static FTP_WORK FirmftpConfig settings;
static FTP_WORK WifiConfig absent_config;
static bool absent_substituted;
static FTP_WORK SdioResult sdio_result;
// ARM11-owned PIO radio state; no DMA or cross-CPU owner. The existing
// FCRAM arena is cleared before logging/network initialization.
static FTP_WORK RadioTransport transport;
static FTP_WORK RadioFirmware firmware;
static FTP_WORK WifiSession connection;
static FTP_WORK WifiAuth authentication;
static FTP_WORK WifiAuthMaterial material;
static FTP_WORK WifiCredentialResult credential_result;
// Normal traffic with explicit PMK/plaintext credential selection.
enum {
  bad_pmk_probe = 0,
  absent_ap_probe = 0
};

_Static_assert(bad_pmk_probe + absent_ap_probe <= 1, "Select one diagnostic");
static uint32_t firmware_io;
static uint8_t failed_blob;
static bool bootstrap_attempted;
static bool connection_attempted;
static bool mounted;
static bool config_read_ok;
static bool storage_ready;
static bool exit_requested;
static uint32_t boot_ticks;
static uint32_t last_ticks;
static uint32_t refresh;
static uint32_t previous_keys;
static uint32_t last_down;
static uint64_t elapsed_ticks;
static uint32_t input_count;
// Platform cache/IPC ownership remains unchanged. Separate cache lines for
// outputs.
static FTP_WORK alignas(32) unsigned char io_buffer[FF_CONFIG_MAX];
// Cache invalidation covers an entire line, including bytes beyond the output.
static FTP_WORK alignas(32) FHandle handle[8];
static FTP_WORK alignas(32) uint32_t io_count[8];
_Static_assert(sizeof(handle) == 32 && sizeof(io_count) == 32,
               "IPC scalar outputs must own their cache lines");
static void log_diagnostics(const char *reason, bool force);
static LogDiagnosticTrigger diagnostic_trigger;
static void log_ftp_events(void);
static void stage_level(const char *name, uint32_t code, LogLevel level) {
  platform_stage = name;
  event_log(&runtime_log,
            level,
            "state",
            "%s (result %lu)",
            name,
            (unsigned long)code);
  ee_printf(
      "\x1b[7;1HStage: %-28s\nResult: %-10lu\n", name, (unsigned long)code);
}

static void stage(const char *name, uint32_t code) {
  stage_level(name, code, LOG_DEBUG);
}

static void stage_error(const char *name, uint32_t code) {
  stage_level(name, code, LOG_ERROR);
}

static const char *model_name(void) {
  static const char *names[] = {
      "3DS", "3DS XL", "New 3DS", "2DS", "New 3DS XL", "New 2DS XL"};
  unsigned model = MCU_getSystemModel();
  return model < 6 ? names[model] : "UNKNOWN";
}

// Sample the complete shoulder-button chord; completing it in either order
// counts as one press. Shutdown takes priority over a simultaneous snapshot.
static void poll_log_controls(uint32_t keys, uint32_t ms) {
  if (keys & KEY_START) {
    exit_requested = true;
  }
  if (!exit_requested &&
      event_log_diagnostic_request(&diagnostic_trigger,
                                   (keys & (KEY_L | KEY_R)) == (KEY_L | KEY_R),
                                   ms)) {
    log_diagnostics("L+R buttons", true);
  }
}

static void log_discovery(void) {
  static NetMdnsState previous_state;
  const NetMdnsResult *discovery = net_ip_mdns_result();
  if (discovery->state == previous_state) {
    return;
  }
  previous_state = discovery->state;
  if (discovery->state == NET_MDNS_READY) {
    event_log(&runtime_log,
              LOG_INFO,
              "network",
              "FTP discoverable at %s.local:%u",
              discovery->hostname,
              discovery->port);
  } else if (discovery->state == NET_MDNS_CONFLICT) {
    event_log(&runtime_log,
              LOG_WARN,
              "network",
              "mDNS name conflict; choose another mdns_hostname; FTP by IP "
              "remains available");
  } else if (discovery->state == NET_MDNS_FAILED) {
    event_log(&runtime_log,
              LOG_WARN,
              "network",
              "mDNS unavailable; FTP by IP remains available");
  }
}

static bool pump(void) {
  uint32_t now = platform_ticks();
  elapsed_ticks += (uint32_t)(now - last_ticks);
  last_ticks = now;
  uint32_t keys = REG_HID_PAD;
  last_down = keys & ~previous_keys;
  previous_keys = keys;
  if (last_down) {
    ++input_count;
  }
  clock_native_poll((uint32_t)(elapsed_ticks / platform_ticks_per_ms()));
  log_native_input(keys, last_down);
  log_native_poll();
  log_discovery();
  poll_log_controls(keys, (uint32_t)(elapsed_ticks / platform_ticks_per_ms()));
  if (keys & KEY_B) {
    stop_requested = true;
  }
  if ((stop_requested || exit_requested) && !stop_notice) {
    stop_notice = true;
    event_log(&runtime_log, LOG_INFO, "service", "Stopping service");
  }
  log_ftp_events();
  // Stop/shutdown stays authoritative throughout draining, including an X
  // edge sampled in the same poll or after the stop button is released.
  if (!stop_requested && !exit_requested && (last_down & KEY_X) &&
      ftp_server_result()->running) {
    bool unlocked = ftp_upload_native_unlock();
    event_log(&runtime_log,
              unlocked ? LOG_INFO : LOG_WARN,
              "FTP",
              "Local write unlock %s (%s uploads)",
              unlocked ? "accepted" : "refused",
              ftp_native_config()->direct_uploads ? "direct" : "staged");
  }
  if (platform_expired(now, refresh, 250u * platform_ticks_per_ms())) {
    refresh = now;
    uint32_t ms = (uint32_t)(elapsed_ticks / platform_ticks_per_ms());
    ee_printf(
        "\x1b[19;1HUptime: %lu.%03lu s  Heartbeat: %c\nInput edges: %lu  Keys: "
        "%03lX  \n",
        (unsigned long)(ms / 1000),
        (unsigned long)(ms % 1000),
        "|/-\\"[(ms / 250) % 4],
        (unsigned long)input_count,
        (unsigned long)keys);
    const TcpDiagResult *tcp = tcp_diag_result();
    const NetIpResult *ip_result = net_ip_result();
    const FtpResult *ftp = ftp_server_result();
    if (ftp->running) {
      const FtpConfig *session_config = ftp_native_config();
      ee_printf("\x1b[4;1HIP: %u.%u.%u.%u:%u          \n",
                ip_result->lease[0],
                ip_result->lease[1],
                ip_result->lease[2],
                ip_result->lease[3],
                session_config->port);
      ee_printf(
          "\x1b[10;1HFTP / trusted LAN  Writes: %-12s\nRoot: "
          "%-31.31s%s\nSessions: %u Logins: %lu Uploads: %lu\nTransfers: %lu "
          "ACKed KiB: %lu\n",
          session_config->unlocked
              ? "ON"
              : (session_config->writes ? "LOCKED (X)" : "OFF"),
          session_config->root,
          strlen(session_config->root) > 31 ? "..." : "   ",
          session_config->sessions,
          (unsigned long)ftp->logins,
          (unsigned long)ftp->uploads,
          (unsigned long)ftp->transfers,
          (unsigned long)(ftp->acked / 1024));
    } else if (tcp->started && !tcp->stopped) {
      ee_printf("\x1b[4;1HIP: %u.%u.%u.%u:%u        \n",
                ip_result->lease[0],
                ip_result->lease[1],
                ip_result->lease[2],
                ip_result->lease[3],
                TCP_DIAG_PORT);
      ee_printf(
          "\x1b[10;1HTCP: %-27s\nSeconds: %lu  Goal: >=600\nBlocks: %lu  "
          "Bytes: %lu\nACKed: %lu / %lu bytes\nTrusted LAN / memory test "
          "only\n",
          tcp->accepted ? "STREAM RUN" : "RUN HOST CLIENT NOW",
          (unsigned long)(tcp->elapsed_ms / 1000),
          (unsigned long)tcp->stream.blocks,
          (unsigned long)tcp->stream.bytes,
          (unsigned long)tcp->acked,
          (unsigned long)tcp->queued);
    }
  }
  if (exit_requested || stop_requested) {
    return true;
  }
  return false;
}

static void radio_stage(SdioStage s) {
  stage(sdio_stage_name(s), 0);
}

static void network_stage(RadioStage s) {
  stage(radio_stage_name(s), 0);
  if (s == RADIO_SCAN) {
    event_log(&runtime_log, LOG_INFO, "network", "Scanning for Wi-Fi networks");
  }
}

static void log_export_root(const char *root) {
  event_log(&runtime_log, LOG_INFO, "FTP", "Export directory: %s", root);
  if (ftp_root_sensitive(root)) {
    event_log(&runtime_log,
              LOG_WARN,
              "FTP",
              "Export root may expose configuration, logs or boot files");
  }
}

static void preflight_stage(WifiSessionStage s) {
  radio_trace_record(&transport,
                     RADIO_TRACE_PHASE,
                     s,
                     authentication.action_count,
                     0,
                     0,
                     authentication.rx_count);
  if (s == FTP_SERVING) {
    if (!attempt_served) {
      attempt_ready = elapsed_ticks / platform_ticks_per_ms();
      const uint8_t *ip = net_ip_result()->lease;
      event_log(&runtime_log,
                LOG_INFO,
                "network",
                "Connected; FTP service ready at %u.%u.%u.%u:%u",
                ip[0],
                ip[1],
                ip[2],
                ip[3],
                ftp_native_config()->port);
    }
    attempt_served = true;
    recovery_online(&recovery);
  }
  if (s == WIFI_STATIC_IP_WAIT) {
    event_log(&runtime_log,
              LOG_INFO,
              "network",
              "Checking configured static IPv4 address");
  }
  if (s == WIFI_CONFIGURE) {
    event_log(
        &runtime_log, LOG_INFO, "network", "Connecting to configured network");
  }
  stage(wifi_stage_name(s), 0);
}

static RadioError wifi_control(void *ctx,
                               uint16_t id,
                               const uint8_t *p,
                               size_t n) {
  return radio_control_try(ctx, id, p, n);
}

static RadioError wifi_receive(
    void *ctx, uint32_t timeout, uint8_t *ep, const uint8_t **p, size_t *n) {
  return radio_receive(ctx, timeout, ep, p, n);
}

static RadioError wifi_transmit(void *ctx,
                                uint8_t ep,
                                const uint8_t *p,
                                size_t n) {
  return radio_data_try(ctx, ep, p, n);
}

static uint32_t wifi_ticks(void *ctx) {
  (void)ctx;
  return platform_ticks();
}

static bool wifi_cancel(void *ctx) {
  (void)ctx;
  return pump();
}

// Saved credentials remain private, bounded and paired with their IP settings.
// Reuse during rescans: Nintendo's configuration cannot change while this FIRM
// owns the console. An explicit INI SSID clears the cached system profiles.
static FTP_WORK SavedNetworks saved_networks;
static bool saved_networks_loaded;
static uint32_t saved_network_error;
static bool prepare_network_credentials(void) {
  saved_network_error = 0;
  wifi_secret_clear(&material, sizeof(material));
  if (!settings.wifi.ssid_length) {
    if (!saved_networks_loaded) {
      stage("SYSTEM NETWORKS", 0);
      log_native_pause();
      uint32_t error = saved_networks_load_native(
          settings.nand_keys_path, &saved_networks, pump);
      if (error) {
        saved_network_error = error;
        event_log(&runtime_log,
                  LOG_ERROR,
                  "network",
                  "System network loading failed (result %lu); configure an "
                  "explicit SSID to override",
                  (unsigned long)error);
        credential_result.error = WIFI_CREDENTIAL_IO;
        credential_result.filesystem_error = error;
        stage_error("FAIL SYSTEM NETWORKS", error);
        return false;
      }
      saved_networks_loaded = true;
      event_log(&runtime_log,
                LOG_INFO,
                "network",
                "Loaded %u saved network(s) from NAND",
                saved_networks.count);
      if (saved_networks.skipped) {
        event_log(&runtime_log,
                  LOG_WARN,
                  "network",
                  "Skipped %u unsupported or invalid saved network record(s)",
                  saved_networks.skipped);
      }
    }
    saved_networks.selected = saved_networks.count;
    return true;  // Selection and fresh entropy happen after scanning.
  }
  saved_networks_loaded = false;
  wifi_secret_clear(&saved_networks, sizeof(saved_networks));
  stage("AUTH / DEVICE ENTROPY", 0);
  return !wifi_load_credentials_native(
      &wifi_config,
      (settings.raw_pmk || wifi_config.security == WIFI_SECURITY_WEP)
          ? NULL
          : settings.passphrase,
      wifi_config.security == WIFI_SECURITY_WEP ? 0 : settings.passphrase_size,
      settings.raw_pmk && wifi_config.security != WIFI_SECURITY_WEP
          ? settings.pmk
          : NULL,
      wifi_config.security == WIFI_SECURITY_WEP ? settings.wep_key : NULL,
      &material,
      &credential_result,
      pump);
}

// The cache owns private profile bytes across scans. Copy its paired Wi-Fi/IP
// settings, then give the credential loader borrowed key inputs; material owns
// the result until authentication and TCP/IP seeding have consumed it.
static bool prepare_selected_credentials(const SavedNetwork *selected) {
  wifi_config = selected->wifi;
  settings.ip = selected->ip;
  event_log(&runtime_log,
            LOG_INFO,
            "network",
            "Connecting using saved network slot %u (%s)",
            selected->slot,
            selected->ip.manual ? "static IPv4" : "DHCP");
  stage("AUTH / DEVICE ENTROPY", 0);
  return !wifi_load_credentials_native(
      &wifi_config,
      NULL,
      0,
      (wifi_config.security == WIFI_SECURITY_WEP ||
       wifi_config.security == WIFI_SECURITY_OPEN)
          ? NULL
          : selected->pmk,
      wifi_config.security == WIFI_SECURITY_WEP ? selected->wep_key : NULL,
      &material,
      &credential_result,
      pump);
}

static const RadioScanPlan *network_scan_plan(void) {
  // Borrow profiles from the persistent application owners; the radio never
  // keeps a stack pointer or copies credentials. Rebuilt after each INI reload.
  static FTP_WORK RadioScanPlan plan;
  _Static_assert(
      (unsigned)SAVED_NETWORK_MAX <= (unsigned)RADIO_SCAN_NETWORK_MAX,
      "Every saved profile must fit in the directed scan plan");
  memset(&plan, 0, sizeof(plan));
  if (saved_networks_loaded && !absent_ap_probe) {
    plan.count = saved_networks.count;
    for (unsigned i = 0; i < plan.count; ++i) {
      plan.networks[i] = &saved_networks.networks[i].wifi;
    }
  } else {
    const WifiConfig *profile = absent_ap_probe ? &absent_config : &wifi_config;
    if (profile->ssid_length) {
      plan.networks[plan.count++] = profile;
    }
  }
  return &plan;
}

static void observe_networks(void *ctx, const uint8_t *packet, size_t size) {
  if (saved_networks_loaded && !absent_ap_probe) {
    saved_networks_observe(&saved_networks, ctx, packet, size);
  } else {
    wifi_observe_scan(ctx, packet, size);
  }
}

static bool reload_settings(void);
// Bounded recent history; boot totals are independent of evicted records.
static Attempt *next_attempt(void) {
  Attempt *a = &attempts[attempt_count % RECOVERY_RECORDS];
  ++attempt_count;
  if (attempt_kept < RECOVERY_RECORDS) {
    ++attempt_kept;
  }
  memset(a, 0, sizeof(*a));
  return a;
}

static const Attempt *recent_attempt(unsigned i) {
  return &attempts[(attempt_count - attempt_kept + i) % RECOVERY_RECORDS];
}

static bool record_attempt(void) {
  const FtpResult *ftp = ftp_server_result();
  const NetIpResult *ip_result = net_ip_result();
  bool clean = recovery_owners_drained(attempt_served,
                                       ftp,
                                       ip_result,
                                       ff_wpa_heap_used(),
                                       ftp_native_storage_safe());
  Attempt *a = next_attempt();
  *a = (Attempt){.started = attempt_started,
                 .ended = elapsed_ticks / platform_ticks_per_ms(),
                 .ready = attempt_ready,
                 .wait_ms = attempt_wait_ms,
                 .kind = attempt_kind,
                 .radio = sdio_result.error,
                 .boot = transport.result.error,
                 .session = connection.result.error,
                 .served = attempt_served,
                 .clean = clean,
                 .mem_high = ip_result->mem_high,
                 .pbuf_high = ip_result->pbuf_high,
                 .tcp_high = ip_result->tcp_high,
                 .segments_high = ip_result->tcp_seg_high,
                 .auth_high = ff_wpa_heap_high()};
  // Failed scans/joins never own the previous service's transfer counters.
  if (attempt_served) {
    a->ftp = *ftp;
    total_uploads += ftp->uploads;
    total_transfers += ftp->transfers;
    total_written += ftp->written;
    total_synced += ftp->synced;
    total_acked += ftp->acked;
  }
  event_log(&runtime_log,
            LOG_DEBUG,
            "recovery",
            "Attempt %llu ended: radio %s, scan %s, session %s; served %s, "
            "cleanup %s",
            (unsigned long long)(attempt_count - 1),
            sdio_error_name(a->radio),
            radio_error_name(a->boot),
            wifi_error_name(a->session),
            a->served ? "yes" : "no",
            clean ? "clean" : "FAILED");
  log_ftp_events();
  service_log_attempt(&runtime_log,
                      a->radio,
                      a->boot,
                      a->session,
                      connection.result.transport_error,
                      clean,
                      a->served,
                      bad_pmk_probe || absent_ap_probe || ftp_native_memory());
  log_native_flush(false);
  return clean;
}

static bool retry_wait(RecoveryStep next) {
  stage(
      next.action == RECOVERY_RESCAN ? "SEEKING NETWORK" : "RADIO RESTART WAIT",
      0);
  ee_printf("\x1b[4;1HIP: disconnected                          \n");
  ee_printf(
      "\x1b[10;1HFTP offline / recovery pending\nWrites: LOCKED                "
      "       \n");
  uint32_t start = platform_ticks();
  log_native_resume();
  while (!platform_expired(
      platform_ticks(), start, next.wait_ms * platform_ticks_per_ms())) {
    if (pump()) {
      log_native_pause();
      return false;
    }
  }
  log_native_pause();
  attempt_wait_ms = (platform_ticks() - start) / platform_ticks_per_ms();
  return !pump();
}

// Consume per-attempt material once. No caller may use it after this handoff,
// whether initialization succeeds or fails; cached saved profiles are separate.
static bool initialize_network_authentication(void) {
  connection.auth = &authentication;
  bool initialized;
  if (bad_pmk_probe) {
    stage("BAD KEY RAM TEST", 0);
    initialized = credential_result.device_nonce &&
                  wifi_bad_pmk_init(&connection, material.pmk, material.nonce);
  } else {
    initialized =
        wifi_auth_from_credentials(&authentication, &wifi_config, &material) &&
        net_tcp_seed(material.pmk, material.nonce) &&
        net_ip_seed_from_entropy(material.nonce, &connection.ip_seed);
    connection.ip_enabled = true;
    connection.ip_config = settings.ip;
    connection.tcp_probe = ftp_native_memory();
    if (!connection.tcp_probe) {
      connection.ftp_config = ftp_native_config();
      connection.ftp_storage = ftp_native_storage(0);
    }
  }
  wifi_secret_clear(&material, sizeof(material));
  return initialized;
}

static void radio_continue(const SdioLink *link,
                           const SdioResult *probe_result,
                           void *ctx) {
  (void)ctx;
  bootstrap_attempted = true;
  pending_restart = (RecoveryStep){0};
  wifi_prepare(&connection, &wifi_config);
  RadioError e =
      radio_run_observed(&transport,
                         link,
                         probe_result,
                         radio_profile(),
                         &firmware,
                         absent_ap_probe ? &absent_config : &wifi_config,
                         network_stage,
                         observe_networks,
                         &connection,
                         network_scan_plan());
  // A wildcard transport scan has no single target SSID. The profile observer
  // supplies the selection; retain transport errors for incomplete scans.
  if (saved_networks_loaded && e == RADIO_AP_UNCONFIGURED) {
    e = transport.result.error = RADIO_OK;
  }
  uint8_t radio_mac[6];
  memcpy(radio_mac, connection.mac, 6);
  bool identity_known =
      connection.result.mac_seen && connection.result.profile_known;
  bool scan_complete =
      e == RADIO_OK || e == RADIO_NO_NETWORKS || e == RADIO_AP_NOT_FOUND;
  if (scan_complete && !absent_ap_probe) {
    if (link->data_clock(link->ctx) != SDIO_OK ||
        link->data_width(link->ctx) != SDIO_OK) {
      e = transport.result.error = RADIO_IO;
    } else if (!bad_pmk_probe &&
               !radio_begin_service(
                   &transport, ftp_native_memory() ? TCP_DIAG_SESSION_MS : 0)) {
      e = transport.result.error = RADIO_ARGUMENT;
    }
  }
  for (;;) {
    if (!e && saved_networks_loaded && !absent_ap_probe) {
      log_native_pause();
      transport.result.target_count = connection.result.bss_matches;
      if (saved_networks.selected >= saved_networks.count) {
        e = transport.result.error = RADIO_AP_NOT_FOUND;
      } else {
        if (!prepare_selected_credentials(
                &saved_networks.networks[saved_networks.selected])) {
          recovery_error = credential_result.error;
          break;
        }
      }
    }
    if (!e && !absent_ap_probe) {
      connection_attempted = true;
      uint8_t data_endpoints = 0, tx_endpoint = 0;
      for (unsigned i = 1; i < RADIO_ENDPOINTS; ++i) {
        if (transport.result.endpoints[i].service >= 0x101 &&
            transport.result.endpoints[i].service <= 0x104) {
          data_endpoints |= (uint8_t)(1u << i);
        }
        if (transport.result.endpoints[i].service == 0x101) {
          tx_endpoint = (uint8_t)i;
        }
      }
      const WifiLink live = {&transport,
                             wifi_control,
                             wifi_receive,
                             wifi_ticks,
                             wifi_cancel,
                             platform_ticks_per_ms(),
                             transport.result.control_endpoint,
                             data_endpoints,
                             wifi_transmit,
                             tx_endpoint};
      bool initialized = initialize_network_authentication();
      if (initialized) {
        event_log(&runtime_log,
                  LOG_INFO,
                  "network",
                  "Connecting with %s",
                  wifi_security_name(wifi_config.security));
        log_native_resume();
        (void)wifi_session_run(&connection, &live, preflight_stage);
        if (connection.result.error == WIFI_WMI_ERROR) {
          radio_trace_failure(&transport, RADIO_WMI_COMMAND_ERROR);
        }
        log_native_pause();
      } else {
        connection.result.error = WIFI_ARGUMENT;
        tcp_diag_stop();
        wifi_auth_clear(&authentication);
      }
    }
    log_native_pause();
    bool clean = record_attempt();
    if (saved_networks_loaded && !bad_pmk_probe && !absent_ap_probe &&
        !ftp_native_memory()) {
      saved_networks_result(
          &saved_networks, connection.result.error, attempt_served);
    }
    if (bad_pmk_probe || absent_ap_probe || ftp_native_memory() || pump()) {
      break;
    }
    RecoveryStep next = recovery_next(&recovery,
                                      transport.result.error,
                                      connection.result.error,
                                      connection.result.transport_error,
                                      clean);
    if (next.action == RECOVERY_STOP) {
      break;
    }
    if (next.action == RECOVERY_RESTART) {
      pending_restart = next;
      break;
    }
    if (!retry_wait(next)) {
      break;
    }
    attempt_started = elapsed_ticks / platform_ticks_per_ms();
    attempt_ready = 0;
    attempt_served = false;
    attempt_kind = RECOVERY_RESCAN;
    connection_attempted = false;
    if (!reload_settings()) {
      break;
    }
    wifi_prepare(&connection, &wifi_config);
    // Same live firmware: READY is not re-emitted. Retain only its verified
    // device identity; fresh scan must select/validate the AP again.
    memcpy(connection.mac, radio_mac, 6);
    connection.result.mac_seen = identity_known;
    connection.result.profile_known = identity_known;
    stage("RADIO RESCAN", 0);
    log_native_resume();
    e = radio_rescan(&transport,
                     &wifi_config,
                     observe_networks,
                     &connection,
                     network_scan_plan());
    if (saved_networks_loaded && e == RADIO_AP_UNCONFIGURED) {
      e = transport.result.error = RADIO_OK;
    }
  }
  wifi_secret_clear(radio_mac, sizeof(radio_mac));
  wifi_secret_clear(&material, sizeof(material));
  ftp_native_clear_credentials();
  wifi_secret_clear(&settings, sizeof(settings));
  // Keep the private cache and failure order through a clean radio restart.
  // The outer owner still erases them on terminal exit or explicit override.
  if (pending_restart.action != RECOVERY_RESTART) {
    wifi_secret_clear(&saved_networks, sizeof(saved_networks));
    saved_networks_loaded = false;
  }
  wifi_secret_clear(transport.rx, sizeof(transport.rx));
  wifi_secret_clear(transport.tx, sizeof(transport.tx));
  wifi_secret_clear(connection.mac, sizeof(connection.mac));
  wifi_secret_clear(connection.bssid, sizeof(connection.bssid));
  wifi_secret_clear(connection.ap_rsn, sizeof(connection.ap_rsn));
  wifi_secret_clear(connection.ap_rsnxe, sizeof(connection.ap_rsnxe));
  for (unsigned i = 0; i < RADIO_AP_MAX; ++i) {
    wifi_secret_clear(transport.result.aps[i].bssid, 6);
  }
  wifi_secret_clear(&absent_config, sizeof(absent_config));
}

static Result read_configuration_file(uint32_t capacity, uint32_t *size) {
  // ARM9 cannot access ARM11-mapped DSP constants. Keep this IPC path in AXI
  // writable data; other storage paths already live in stack/FCRAM buffers.
  static char path[] = "sdmc:/3ds/firmftp/firmftp.ini";
  Result res = fOpen(handle, path, FA_READ | FA_OPEN_EXISTING);
  if (res != RES_OK) {
    return res;
  }
  uint32_t n = fSize(handle[0]);
  if (n > capacity) {
    res = RES_OUT_OF_RANGE;
  } else {
    io_count[0] = 0;
    res = fRead(handle[0], io_buffer, n, io_count);
    if (res == RES_OK && io_count[0] != n) {
      res = E_SHORT_IO;
    }
  }
  Result closed = fClose(handle[0]);
  if (res == RES_OK) {
    res = closed;
  }
  if (res == RES_OK) {
    *size = n;
  }
  return res;
}

static bool reload_settings(void) {
  // Synchronous config I/O shares ARM9 with FTP and the file logger. Check
  // before opening the INI or mutating settings, not only in ftp_native_load.
  if (!ftp_native_storage_safe() || log_native_storage_busy()) {
    recovery_error = E_STORAGE_BUSY;
    stage_error("FAIL RECONNECT STORAGE", recovery_error);
    return false;
  }
  if (stop_requested || exit_requested) {
    return false;
  }
  stage("RECONNECT CONFIG", recovery.retries + recovery.restarts);
  uint32_t n = 0;
  Result res = read_configuration_file(FF_CONFIG_MAX, &n);
  bool parsed = !res && firmftp_config(io_buffer, n, &settings);
  wifi_secret_clear(io_buffer, sizeof(io_buffer));
  if (!parsed) {
    recovery_error = res ? res : E_CONFIG;
    stage_error("FAIL RECONNECT CONFIG", recovery_error);
    return false;
  }
  clock_native_configure(settings.ftp.timezone_offset_minutes);
  bool root_changed = strcmp(settings.ftp.root, ftp_native_config()->root) != 0;
  wifi_config = settings.wifi;
  if (settings.ftp.memory || !ftp_native_load(&settings.ftp, pump)) {
    recovery_error = E_ROOT;
    stage_error("FAIL RECONNECT ROOT", recovery_error);
    return false;
  }
  if (root_changed) {
    log_export_root(settings.ftp.root);
  }
  bool ready = prepare_network_credentials();
  firmftp_config_clear_key(&settings);
  wifi_secret_clear(&settings.ftp, sizeof(settings.ftp));
  return ready;
}

static bool storage_before(void) {
  stage("PXI", 0);
  PXI_init();
  stage("SD MOUNT", 0);
  Result res = fMount(FS_DRIVE_SDMC);
  if (res) {
    stage_error("FAIL SD MOUNT", res);
    return false;
  }
  mounted = true;
  stage("CONFIG READ", 0);
  uint32_t n = 0;
  res = read_configuration_file(FF_CONFIG_MAX, &n);
  if (res) {
    stage_error("FAIL CONFIG READ", res);
    return false;
  }
  unsigned parsed = firmftp_config(io_buffer, n, &settings) ? 0 : 1;
  wifi_config = settings.wifi;
  wifi_secret_clear(io_buffer, sizeof(io_buffer));
  if (parsed) {
    stage_error("FAIL CONFIG", E_CONFIG + parsed);
    return false;
  }
  stage("EXPORT ROOT", 0);
  if (!ftp_native_root_check(settings.ftp.root)) {
    stage_error("FAIL EXPORT ROOT", E_ROOT);
    return false;
  }
  clock_native_configure(settings.ftp.timezone_offset_minutes);
  config_read_ok = true;
  log_native_configure(settings.log_display_level,
                       settings.log_file_level,
                       settings.log_file,
                       settings.log_scrollback_bytes,
                       settings.log_file_max_bytes,
                       settings.log_keep_files);
  log_export_root(settings.ftp.root);
  ee_printf("\x1b[6;1HSD config: PASS  Export root: PASS\n");
  return true;
}

static void show_radio(void) {
  const RadioResult *radio_result = &transport.result;
  const WifiSessionResult *connection_result = &connection.result;
  ee_printf("\x1b[9;1HSDIO: %-25s\n", sdio_error_name(sdio_result.error));
  ee_printf("ID: %04X:%04X Chip: %08lX\n",
            sdio_result.vendor,
            sdio_result.device,
            (unsigned long)sdio_result.chip_id);
  ee_printf("Radio: %-27s\n",
            connection_attempted ? wifi_error_name(connection_result->error)
                                 : radio_error_name(radio_result->error));
  ee_printf("Last: %-25s\n",
            connection_attempted ? wifi_stage_name(connection_result->stage)
                                 : radio_stage_name(radio_result->stage));
  if (absent_ap_probe) {
    ee_printf("Known AP seen: %u  Test matches: %u\n",
              connection_result->bss_matches != 0,
              radio_result->target_count);
  } else {
    ee_printf("Selected MHz: %u  WPA2/AES: %u\n",
              connection_result->selected_frequency,
              connection_result->security_compatible);
  }
  ee_printf("HTC: %u WMI: %u  FW checked: %u/4\n",
            radio_result->htc_ready,
            radio_result->wmi_ready,
            radio_result->verified_blobs);
  ee_printf("Assoc: %u  M4 TX: %lu  Keys: %lu\n",
            connection_result->associated,
            (unsigned long)authentication.result.m4_submitted,
            (unsigned long)connection_result->keys_submitted);
  ee_printf("Reset held: %u  FW I/O: %lu / %u\n",
            sdio_result.quiesced,
            (unsigned long)firmware_io,
            failed_blob);
  if (connection_attempted) {
    if (connection_result->error == WIFI_DATA_FORMAT) {
      ee_printf("Frame check: %-23s\n",
                net_frame_check_name(connection_result->frame.check));
    } else {
      ee_printf("WPA2: %-18s IPv4: %u\n",
                wifi_auth_error_name(authentication.result.error),
                net_ip_result()->lease_obtained);
    }
  } else if (radio_result->error == RADIO_CHANNEL_LIST) {
    ee_printf("CH check: %-22s\n",
              radio_channel_check_name(radio_result->channel.check));
  } else {
    ee_printf("HTC check: %-21s\n",
              radio_htc_check_name(radio_result->htc.check));
  }
  if (absent_ap_probe) {
    ee_printf("\x1b[18;1HAbsent AP: no association expected\n");
  } else if (bad_pmk_probe) {
    ee_printf("\x1b[18;1HBad key: auth rejection expected\n");
  } else {
    ee_printf("\x1b[18;1HTCP: %-19s Check: %u\n",
              tcp_diag_error_name(tcp_diag_result()->error),
              tcp_diag_result()->stream.error);
  }
  const NetIpResult *ip_result = net_ip_result();
  ee_printf("GTK updates: %lu  Replies: %lu\n",
            (unsigned long)authentication.result.group_keys_submitted,
            (unsigned long)authentication.result.group2_submitted);
  if (ip_result->lease_obtained) {
    ee_printf("\x1b[4;1HLease: %u.%u.%u.%u (closed)    \n",
              ip_result->lease[0],
              ip_result->lease[1],
              ip_result->lease[2],
              ip_result->lease[3]);
  }
}

static void firmware_progress(const char *name) {
  stage(name, 0);
}

static void diagnostics(void) {
  if (!storage_before()) {
    return;
  }
  stage("FTP CONFIG / ROOT", 0);
  if (!ftp_native_load(&settings.ftp, pump)) {
    stage_error("FAIL FTP CONFIG / ROOT", 1);
    return;
  }
  bool ready;
  if (absent_ap_probe) {
    stage("ABSENT AP RAM TEST", 0);
    ready = absent_substituted =
        wifi_absent_config(&absent_config, &wifi_config);
    credential_result.slot =
        UINT8_MAX; /* No auth input or nonce reservation. */
    if (!ready) {
      stage_error("FAIL AP TEST INPUT", E_AP_TEST);
      return;
    }
  } else {
    ready = prepare_network_credentials();
  }
  firmftp_config_clear_key(&settings);
  wifi_secret_clear(&settings.ftp, sizeof(settings.ftp));
  if (ready) {
    log_native_flush(false);
    event_log(&runtime_log, LOG_INFO, "network", "Starting Wi-Fi");
    stage("FW SOURCE", 0);
    firmware_io = radio_load_native(&firmware,
                                    settings.nand_keys_path,
                                    &failed_blob,
                                    pump,
                                    firmware_progress);
    if (!firmware_io) {
      if (firmware.from_nand) {
        event_log(&runtime_log,
                  LOG_INFO,
                  "firmware",
                  "Loaded Wi-Fi firmware from NAND (NWM v%lu)",
                  (unsigned long)firmware.nwm_version);
        event_log(&runtime_log,
                  LOG_DEBUG,
                  "firmware",
                  "NAND firmware: applied %lu key database entries; other "
                  "slots retain boot keys",
                  (unsigned long)firmware.nand_keys_loaded);
      } else {
        event_log(&runtime_log,
                  LOG_INFO,
                  "firmware",
                  "Loaded Wi-Fi firmware from SD override");
      }
    } else if (firmware_io != NWM_CANCELLED) {
      event_log(&runtime_log,
                LOG_ERROR,
                "firmware",
                "Firmware loading failed: %s (result %lu)",
                nwm_error_name(firmware_io),
                (unsigned long)firmware_io);
    }
    if (!firmware_io) {
      uint8_t checked, mismatches;
      RadioError validation = radio_verify_firmware(
          radio_profile(), &firmware, &checked, &mismatches);
      if (!validation && mismatches) {
        event_log(&runtime_log,
                  LOG_WARN,
                  "firmware",
                  "Wi-Fi firmware differs from the tested version; "
                  "compatibility may be affected");
      }
    }
    while (!firmware_io) {
      attempt_served = false;
      attempt_ready = 0;
      attempt_started = elapsed_ticks / platform_ticks_per_ms();
      bootstrap_attempted = connection_attempted = false;
      pending_restart = (RecoveryStep){0};
      uint64_t previous = attempt_count;
      memset(&transport.result, 0, sizeof(transport.result));
      memset(&connection.result, 0, sizeof(connection.result));
      log_native_resume();
      (void)sdio_session_native(
          &sdio_result, pump, radio_stage, radio_continue, NULL);
      log_native_pause();
      if (previous == attempt_count) {
        (void)record_attempt();
      }
      attempts[(attempt_count - 1) % RECOVERY_RECORDS].radio =
          sdio_result.error;
      attempts[(attempt_count - 1) % RECOVERY_RECORDS].clean &=
          sdio_result.quiesced;
      if (pump() || sdio_result.error != SDIO_OK || !sdio_result.quiesced ||
          pending_restart.action != RECOVERY_RESTART) {
        break;
      }
      // Timeout fallback only: SDIO has now safely reset its own radio.
      if (!retry_wait(pending_restart) || !reload_settings()) {
        break;
      }
      attempt_kind = RECOVERY_RESTART;
    }
  }
  wifi_secret_clear(&material, sizeof(material));
  wifi_secret_clear(&saved_networks, sizeof(saved_networks));
  saved_networks_loaded = false;
  wifi_auth_clear(&authentication);
  show_radio();
  // Probe always quiesces its own controller before ARM9 storage is touched.
  stage("SD ROOT STATUS", 0);
  Result res = 0;
  storage_ready = ftp_native_root_check(ftp_native_config()->root);
  ee_printf("\x1b[6;1HSD config: PASS  Export root: %-7s\n",
            storage_ready ? "PASS" : "FAIL");
  if (!storage_ready) {
    stage_error("FAIL SD ROOT STATUS", res ? res : E_ROOT);
  } else if (recovery_error) {
    stage_error("FAIL RECONNECT INPUT", recovery_error);
  } else if (saved_network_error) {
    stage_error("FAIL SYSTEM NETWORKS", saved_network_error);
  } else if (credential_result.error) {
    ee_printf("\x1b[17;1HAuth input: %-23s\n",
              wifi_credential_error_name(credential_result.error));
    stage_error("FAIL AUTH INPUT",
                credential_result.filesystem_error
                    ? credential_result.filesystem_error
                    : credential_result.error);
  } else if (firmware_io) {
    if (firmware_io == NWM_CANCELLED) {
      stage("FW CANCELLED", 0);
    } else {
      stage_error("FAIL FW LOAD", firmware_io);
    }
  } else if (sdio_result.error) {
    stage_level(sdio_result.error == SDIO_CANCELLED ? "SERVICE STOPPED"
                                                    : "RADIO SAFE STOP",
                sdio_result.error,
                sdio_result.error == SDIO_CANCELLED ? LOG_DEBUG : LOG_ERROR);
  } else if (absent_ap_probe) {
    bool expected = absent_substituted &&
                    wifi_absent_rejected(&transport.result, &connection) &&
                    !connection_attempted && sdio_result.quiesced &&
                    !credential_result.reserved && !net_ip_result()->started &&
                    !tcp_diag_result()->started;
    stage_level(expected ? "AP ABSENT CHECK PASSED" : "AP ABSENT CHECK FAILED",
                transport.result.error ? transport.result.error : E_AP_TEST,
                expected ? LOG_INFO : LOG_ERROR);
  } else if (transport.result.error) {
    stage_level(
        transport.result.error == RADIO_CANCELLED ? "SERVICE STOPPED"
                                                  : "RADIO SAFE STOP",
        transport.result.error,
        transport.result.error == RADIO_CANCELLED ? LOG_DEBUG : LOG_ERROR);
  } else if (bad_pmk_probe) {
    bool expected = wifi_bad_pmk_rejected(&connection) &&
                    sdio_result.quiesced && !net_ip_result()->started &&
                    !tcp_diag_result()->started;
    stage_level(expected ? "BAD KEY CHECK PASSED" : "BAD KEY CHECK FAILED",
                connection.result.error,
                expected ? LOG_INFO : LOG_ERROR);
  } else {
    stage_level(
        connection.result.error == WIFI_CANCELLED ? "SERVICE STOPPED"
        : connection.result.error                 ? "NETWORK SAFE STOP"
                                                  : "TCP CHECK PASSED",
        connection.result.error,
        connection.result.error && connection.result.error != WIFI_CANCELLED
            ? LOG_ERROR
            : LOG_DEBUG);
  }
#if FIRMFTP_RADIO_TRACE
  if (transport.trace.frozen) {
    log_diagnostics("radio failure", false);
  }
#endif
}

// Detailed telemetry is explicit (L+R) or best-effort on exit. It appends to
// the same chronological log. Only a manual request bypasses the level filter.
static bool append_log(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));
static bool append_log(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  event_log_v(&runtime_log, LOG_DEBUG, "details", fmt, args);
  va_end(args);
  return true;
}

static void log_diagnostics(const char *reason, bool force) {
  if (!event_log_diagnostics_begin(&runtime_log, force)) {
    return;
  }
  const FtpResult *live = ftp_server_result();
  uint64_t uploads = total_uploads, transfers = total_transfers,
           written = total_written, synced = total_synced, acked = total_acked;
  if (live->running) {
    uploads += live->uploads;
    transfers += live->transfers;
    written += live->written;
    synced += live->synced;
    acked += live->acked;
  }
  event_log(&runtime_log,
            LOG_INFO,
            "FTP",
            "%s totals: uploads %llu, transfers %llu; written %llu B, synced "
            "%llu B, download ACKed %llu B",
            reason,
            (unsigned long long)uploads,
            (unsigned long long)transfers,
            (unsigned long long)written,
            (unsigned long long)synced,
            (unsigned long long)acked);
  if (!event_log_enabled(&runtime_log, LOG_DEBUG)) {
    event_log_diagnostics_end(&runtime_log);
    return;
  }
  event_log(&runtime_log,
            LOG_DEBUG,
            "diagnostics",
            "BEGIN detailed diagnostics: %s",
            reason);
  radio_trace_log(&transport, &runtime_log);
  bool ok = append_log(
      "Diagnostic counters at this "
      "checkpoint\nbuild=%s\nmodel=%s\nnetwork=%s\nauthentication=SEE_"
      "COUNTERS\nip=SEE_COUNTERS\nftp_writes=SEE_COUNTERS\n"
      "firmware_profile=ar6014-nwm-11264\nconfig_read_ok=%u "
      "export_root_ok_after=%u\ninput_edges=%lu\n"
      "radio_error=%u %s stage=%u %s elapsed_ticks=%lu quiesced=%u\n"
      "controller_revision=%04x ports=%04x ocr=%08lx rca=%04x\n"
      "cccr=%02x sd_revision=%02x caps=%02x functions=%u io_enable=%02x "
      "io_ready=%02x irq_enable=%02x bus=%02x\n"
      "vendor=%04x device=%04x identity_valid=%u common_cis=%06lx "
      "f0_max_block=%u\n"
      "chip_id=%08lx chip_id_valid=%u\n"
      "commands=%lu cmd52_read_bytes=%lu cmd52_write_bytes=%lu "
      "pio_read_bytes=%lu pio_write_bytes=%lu data_commands_ok=%lu\n"
      "last_command=%04x arg=%08lx response=%08lx status=%08lx "
      "error_status=%08lx\n",
      FIRMFTP_BUILD_ID,
      model_name(),
      absent_ap_probe
          ? "AP_ABSENCE_TEST"
          : (bad_pmk_probe
                 ? "WPA2_BAD_PMK_TEST"
                 : (ftp_native_memory() ? "WPA2_TCP_MEMORY" : "WPA2_FTP")),
      config_read_ok,
      storage_ready,
      (unsigned long)input_count,
      sdio_result.error,
      sdio_error_name(sdio_result.error),
      sdio_result.stage,
      sdio_stage_name(sdio_result.stage),
      (unsigned long)sdio_result.elapsed_ticks,
      sdio_result.quiesced,
      sdio_result.controller_revision,
      sdio_result.controller_ports,
      (unsigned long)sdio_result.ocr,
      sdio_result.rca,
      sdio_result.revision,
      sdio_result.sd_revision,
      sdio_result.capabilities,
      sdio_result.num_functions,
      sdio_result.io_enable,
      sdio_result.io_ready,
      sdio_result.irq_enable,
      sdio_result.bus_interface,
      sdio_result.vendor,
      sdio_result.device,
      sdio_result.identity_valid,
      (unsigned long)sdio_result.common_cis,
      sdio_result.function0_max_block,
      (unsigned long)sdio_result.chip_id,
      sdio_result.chip_id_valid,
      (unsigned long)sdio_result.commands,
      (unsigned long)sdio_result.direct_read_bytes,
      (unsigned long)sdio_result.direct_write_bytes,
      (unsigned long)sdio_result.pio_read_bytes,
      (unsigned long)sdio_result.pio_write_bytes,
      (unsigned long)sdio_result.data_commands_ok,
      sdio_result.last_command,
      (unsigned long)sdio_result.last_arg,
      (unsigned long)sdio_result.last_response,
      (unsigned long)sdio_result.last_status,
      (unsigned long)sdio_result.last_error_status);
  if (ok) {
    ok = append_log(
        "sdio_cis_speed=%02x cis_max_hz=%lu data_clock_hz=%lu "
        "data_clock_reg=%04x data_clock_verified=%u bus_width=%u\n",
        sdio_result.cis_speed,
        (unsigned long)sdio_result.cis_max_hz,
        (unsigned long)sdio_result.data_clock_hz,
        sdio_result.data_clock_reg,
        sdio_result.data_clock_verified,
        sdio_result.data_bus_width);
  }
  if (ok) {
    ok = append_log(
        "sdio_width_attempted=%u width_verified=%u bus_before=%02x "
        "bus_after=%02x caps_before=%02x caps_after=%02x host_option=%04x\n",
        sdio_result.data_width_attempted,
        sdio_result.data_width_verified,
        sdio_result.width_bus_before,
        sdio_result.width_bus_after,
        sdio_result.width_caps_before,
        sdio_result.width_caps_after,
        sdio_result.data_option);
  }
  if (ok) {
    ok = append_log(
        "cis_headers=%u last_address=%06lx id=%02x length=%02x id_valid=%u "
        "length_valid=%u\n"
        "cis_empty_tuples=%u first_empty_address=%06lx first_empty_id=%02x\n",
        sdio_result.cis_tuple_count,
        (unsigned long)sdio_result.cis_tuple_address,
        sdio_result.cis_tuple_id,
        sdio_result.cis_tuple_length,
        sdio_result.cis_tuple_id_valid,
        sdio_result.cis_tuple_length_valid,
        sdio_result.cis_empty_tuples,
        (unsigned long)sdio_result.cis_first_empty_address,
        sdio_result.cis_first_empty_id);
  }
  for (unsigned i = 0; ok && i < sdio_result.num_functions && i < 7; ++i) {
    const SdioFunction *f = &sdio_result.functions[i];
    ok = append_log(
        "function=%u interface=%02x extended=%02x cis=%06lx block_size=%u\n",
        i + 1,
        f->interface_code,
        f->extended_interface,
        (unsigned long)f->cis,
        f->block_size);
  }
  const RadioResult *radio_result = &transport.result;
  if (ok) {
    ok = append_log(
        "bootstrap_attempted=%u firmware_io=%lu failed_blob=%u "
        "ssid_configured=%u\n"
        "bootstrap_error=%u %s stage=%u %s elapsed_ticks=%lu ticks_per_ms=%lu\n"
        "verified_blobs=%u firmware_mismatch_mask=%02x expanded_bytes=%lu "
        "uploaded_payload_bytes=%lu\n"
        "bmi_version=%08lx type=%lu commands=%lu last_cmd=%lu "
        "helper_result=%08lx\n"
        "board_before=%lu board_after=%lu board_pointer=%08lx\n"
        "htc_ready=%u wmi_ready=%u wmi_version=%08lx version12=%u version14=%u "
        "phy=%u\n"
        "credit_total=%u available=%u size=%u returned=%lu control_ep=%u "
        "max_eps=%u\n"
        "rx_packets=%lu tx_packets=%lu unknown_events=%lu last_event=%04x "
        "length=%u\n"
        "host_status=%02x cpu_status=%02x error_status=%02x count_status=%02x "
        "lookahead_valid=%02x\n"
        "scan_done=%u status=%lu channels=%u ap_count=%u target_count=%u "
        "bss_events=%u overflow=%u rejected_bss=%lu\n",
        bootstrap_attempted,
        (unsigned long)firmware_io,
        failed_blob,
        wifi_config.ssid_length != 0,
        radio_result->error,
        radio_error_name(radio_result->error),
        radio_result->stage,
        radio_stage_name(radio_result->stage),
        (unsigned long)radio_result->elapsed_ticks,
        (unsigned long)platform_ticks_per_ms(),
        radio_result->verified_blobs,
        radio_result->firmware_mismatch_mask,
        (unsigned long)radio_result->expanded_bytes,
        (unsigned long)radio_result->upload_bytes,
        (unsigned long)radio_result->bmi_version,
        (unsigned long)radio_result->bmi_type,
        (unsigned long)radio_result->bmi_commands,
        (unsigned long)radio_result->bmi_last_command,
        (unsigned long)radio_result->helper_result,
        (unsigned long)radio_result->board_before,
        (unsigned long)radio_result->board_after,
        (unsigned long)radio_result->board_pointer,
        radio_result->htc_ready,
        radio_result->wmi_ready,
        (unsigned long)radio_result->wmi_version,
        radio_result->wmi_version12,
        radio_result->wmi_version14,
        radio_result->phy,
        radio_result->credit_total,
        radio_result->credit_available,
        radio_result->credit_size,
        (unsigned long)radio_result->credit_returned,
        radio_result->control_endpoint,
        radio_result->max_endpoints,
        (unsigned long)radio_result->rx_packets,
        (unsigned long)radio_result->tx_packets,
        (unsigned long)radio_result->unknown_events,
        radio_result->last_event,
        radio_result->last_event_size,
        radio_result->host_status,
        radio_result->cpu_status,
        radio_result->error_status,
        radio_result->count_status,
        radio_result->lookahead_valid,
        radio_result->scan_done,
        (unsigned long)radio_result->scan_status,
        radio_result->channel_count,
        radio_result->ap_count,
        radio_result->target_count,
        radio_result->bss_events,
        radio_result->ap_overflow,
        (unsigned long)radio_result->rejected_bss);
  }
  if (ok) {
    ok = append_log(
        "htc_check=%u %s lookahead=%08lx header_valid=%u header=%08lx "
        "control0=%02x control1=%02x\n"
        "htc_payload_bytes=%u control_valid=%u control_id=%04x ready_valid=%u "
        "ready_credits=%u ready_credit_size=%u ready_endpoints=%u\n",
        radio_result->htc.check,
        radio_htc_check_name(radio_result->htc.check),
        (unsigned long)radio_result->htc.lookahead,
        radio_result->htc.header_valid,
        (unsigned long)radio_result->htc.header,
        radio_result->htc.control[0],
        radio_result->htc.control[1],
        radio_result->htc.payload_bytes,
        radio_result->htc.control_valid,
        radio_result->htc.control_id,
        radio_result->htc.ready_valid,
        radio_result->htc.ready_credits,
        radio_result->htc.ready_credit_size,
        radio_result->htc.ready_endpoints);
  }
  if (ok) {
    ok = append_log(
        "htc_service_valid=%u service_id=%04x status=%u endpoint=%u "
        "maximum=%u\n",
        radio_result->htc.service_valid,
        radio_result->htc.service_id,
        radio_result->htc.service_status,
        radio_result->htc.service_endpoint,
        radio_result->htc.service_max_message);
  }
  if (ok) {
    ok = append_log(
        "channel_check=%u %s header_valid=%u byte0=%02x count=%u "
        "payload_bytes=%u expected_bytes=%u\n"
        "channel_entry_valid=%u index=%u frequency=%u\n",
        radio_result->channel.check,
        radio_channel_check_name(radio_result->channel.check),
        radio_result->channel.header_valid,
        radio_result->channel.reserved,
        radio_result->channel.count,
        radio_result->channel.payload_bytes,
        radio_result->channel.expected_bytes,
        radio_result->channel.entry_valid,
        radio_result->channel.entry_index,
        radio_result->channel.frequency);
  }
  if (ok) {
    ok = append_log("wmi_command_error_valid=%u command=%04x code=%u\n",
                    radio_result->wmi_command_error_valid,
                    radio_result->wmi_command_error_id,
                    radio_result->wmi_command_error_code);
  }
  for (unsigned i = 0; ok && i < radio_result->verified_blobs && i < 4; ++i) {
    const RadioBlobSpec *b = &radio_profile()->blobs[i];
    uint8_t digest[32];
    char hash[65];
    if (!radio_sha256(firmware.data[i], firmware.size[i], digest)) {
      ok = false;
      break;
    }
    for (unsigned j = 0; j < 32; ++j) {
      snprintf(hash + 2 * j, 3, "%02x", digest[j]);
    }
    ok = append_log("firmware=%s bytes=%lu sha256=%s\n",
                    b->name,
                    (unsigned long)firmware.size[i],
                    hash);
  }
  for (unsigned i = 1; ok && i < RADIO_ENDPOINTS; ++i) {
    if (radio_result->endpoints[i].service) {
      ok = append_log("endpoint=%u service=%04x maximum=%u debt=%u\n",
                      i,
                      radio_result->endpoints[i].service,
                      radio_result->endpoints[i].max_message,
                      radio_result->endpoints[i].debt);
    }
  }
  for (unsigned i = 0;
       ok && i < radio_result->channel_count && i < RADIO_CHANNELS;
       ++i) {
    ok = append_log("channel_index=%u mhz=%u\n", i, radio_result->channels[i]);
  }
  for (unsigned i = 0; ok && i < radio_result->ap_count; ++i) {
    ok = append_log(
        "ap_index=%u mhz=%u rssi=%d privacy_rsn_bits=%u target_match=%u\n",
        i,
        radio_result->aps[i].frequency,
        radio_result->aps[i].rssi,
        radio_result->aps[i].security,
        radio_result->aps[i].target_match);
  }
  const WifiSessionResult *connection_result = &connection.result;
  if (ok) {
    ok = append_log(
        "bad_pmk_test=%u ram_key_substituted=%u expected_auth_rejection=%u\n",
        bad_pmk_probe,
        connection_result->bad_pmk_substituted,
        wifi_bad_pmk_rejected(&connection));
  }
  if (ok) {
    ok = append_log(
        "absent_ap_test=%u ram_ssid_substituted=%u known_ap_matches=%lu "
        "expected_ap_absence=%u auth_input_skipped=%u\n",
        absent_ap_probe,
        absent_substituted,
        (unsigned long)connection_result->bss_matches,
        absent_substituted &&
            wifi_absent_rejected(&transport.result, &connection),
        absent_ap_probe);
  }
  if (ok) {
    ok = append_log(
        "connection_attempted=%u error=%u %s stage=%u %s elapsed_ticks=%lu\n"
        "wifi_profile=nwm-host-auth1-configured-cipher-match8-directed\n"
        "mac_seen=%u profile_known=%u selected=%u mhz=%u rssi=%d rsn_caps=%04x "
        "compatible=%u\n"
        "bss_matches=%lu eligible_events=%lu malformed_rsn=%lu "
        "unsupported_security=%lu\n"
        "associated=%u eapol_m1=%u disconnect_submitted=%u control_frames=%lu "
        "data_frames=%lu ignored_data=%lu eapol_frames=%lu\n"
        "wifi_last_command=%04x bytes=%u last_event=%04x bytes=%u "
        "transport_error=%u\n"
        "command_error_valid=%u id=%04x code=%u disconnect_valid=%u reason=%u "
        "status=%u bytes=%u\n"
        "disconnect_full=%u declared_assoc_bytes=%u available_tail_bytes=%u\n"
        "assoc_bytes=%u beacon_ie_bytes=%u request_bytes=%u response_bytes=%u\n"
        "data_ep=%u info=%02x bytes=%u ethertype=%04x eapol_version=%u "
        "descriptor=%u key_info=%04x key_length=%u key_data_bytes=%u\n",
        connection_attempted,
        connection_result->error,
        wifi_error_name(connection_result->error),
        connection_result->stage,
        wifi_stage_name(connection_result->stage),
        (unsigned long)connection_result->elapsed_ticks,
        connection_result->mac_seen,
        connection_result->profile_known,
        connection_result->selected,
        connection_result->selected_frequency,
        connection_result->selected_rssi,
        connection_result->rsn_capabilities,
        connection_result->security_compatible,
        (unsigned long)connection_result->bss_matches,
        (unsigned long)connection_result->eligible_events,
        (unsigned long)connection_result->malformed_rsn,
        (unsigned long)connection_result->unsupported_security,
        connection_result->associated,
        connection_result->eapol_m1,
        connection_result->disconnect_submitted,
        (unsigned long)connection_result->control_frames,
        (unsigned long)connection_result->data_frames,
        (unsigned long)connection_result->ignored_data,
        (unsigned long)connection_result->eapol_frames,
        connection_result->last_command,
        connection_result->last_command_bytes,
        connection_result->last_event,
        connection_result->last_event_bytes,
        connection_result->transport_error,
        connection_result->command_error_valid,
        connection_result->command_error_id,
        connection_result->command_error_code,
        connection_result->disconnect_valid,
        connection_result->disconnect_reason,
        connection_result->disconnect_status,
        connection_result->disconnect_bytes,
        connection_result->disconnect_full,
        connection_result->disconnect_assoc_bytes,
        connection_result->disconnect_tail_bytes,
        connection_result->assoc_bytes,
        connection_result->beacon_ie_bytes,
        connection_result->assoc_request_bytes,
        connection_result->assoc_response_bytes,
        connection_result->data_endpoint,
        connection_result->data_info,
        connection_result->data_bytes,
        connection_result->ethertype,
        connection_result->eapol_version,
        connection_result->descriptor,
        connection_result->key_info,
        connection_result->key_length,
        connection_result->key_data_bytes);
  }
  if (ok) {
    const WifiTargetStats *stats = &connection_result->target_stats;
    ok = append_log(
        "target_stats enabled=%u pending=%u disabled=%u requests=%lu "
        "reports=%lu timeouts=%lu send_failures=%lu invalid_reports=%lu "
        "command_errors=%lu code=%u bytes=%u last_report_ms=%lu\n"
        "target_tx_packets=%lu failed=%lu retries=%lu "
        "target_rx_packets=%lu errors=%lu crc_errors=%lu key_misses=%lu "
        "decrypt_errors=%lu\n",
        stats->enabled,
        stats->pending,
        stats->disabled,
        (unsigned long)stats->requests,
        (unsigned long)stats->reports,
        (unsigned long)stats->timeouts,
        (unsigned long)stats->send_failures,
        (unsigned long)stats->invalid_reports,
        (unsigned long)stats->command_errors,
        stats->command_error,
        stats->last_report_bytes,
        (unsigned long)stats->last_report_ms,
        (unsigned long)stats->tx_packets,
        (unsigned long)stats->tx_failed,
        (unsigned long)stats->tx_retries,
        (unsigned long)stats->rx_packets,
        (unsigned long)stats->rx_errors,
        (unsigned long)stats->rx_crc_errors,
        (unsigned long)stats->rx_key_misses,
        (unsigned long)stats->rx_decrypt_errors);
  }
  if (ok) {
    ok = append_log(
        "data_check=%u %s length_present=%u declared=%u available=%u "
        "llc_snap=%u snap_valid=%u snap_type=%04x padding=%u\n"
        "padded_frames=%lu padding_bytes=%lu padded_arp_frames=%lu "
        "padded_ip_frames=%lu\n",
        connection_result->frame.check,
        net_frame_check_name(connection_result->frame.check),
        connection_result->frame.length_present,
        connection_result->frame.declared,
        connection_result->frame.available,
        connection_result->frame.llc_snap,
        connection_result->frame.snap_valid,
        connection_result->frame.ethertype,
        connection_result->frame.padding,
        (unsigned long)connection_result->padded_frames,
        (unsigned long)connection_result->padding_bytes,
        (unsigned long)connection_result->padded_arp_frames,
        (unsigned long)connection_result->padded_ip_frames);
  }
  if (ok) {
    ok = append_log(
        "unsupported_llc=%lu unsupported_oui=%lu ignored_check=%u "
        "ignored_declared=%u ignored_available=%u ignored_llc_snap=%u "
        "ignored_padding=%u\n",
        (unsigned long)connection_result->unsupported_llc,
        (unsigned long)connection_result->unsupported_oui,
        connection_result->ignored_frame.check,
        connection_result->ignored_frame.declared,
        connection_result->ignored_frame.available,
        connection_result->ignored_frame.llc_snap,
        connection_result->ignored_frame.padding);
  }
  if (ok) {
    ok = append_log(
        "rx_polls=%lu rx_poll_ticks=%lu rx_poll_max_ticks=%lu "
        "rx_poll_timeouts=%lu\n",
        (unsigned long)connection_result->rx_polls,
        (unsigned long)connection_result->rx_poll_ticks,
        (unsigned long)connection_result->rx_poll_max_ticks,
        (unsigned long)connection_result->rx_poll_timeouts);
  }
  if (ok) {
    ok = append_log(
        "device_nonce=%u entropy_error=%u %s entropy_words=%lu "
        "entropy_ticks=%lu plaintext_config=%u\n",
        credential_result.device_nonce,
        credential_result.entropy.error,
        wifi_entropy_error_name(credential_result.entropy.error),
        (unsigned long)credential_result.entropy.words,
        (unsigned long)credential_result.entropy.elapsed_ticks,
        wifi_config.plaintext_credentials);
  }
  const WifiAuthResult *auth = &authentication.result;
  if (ok) {
    ok = append_log(
        "credential_error=%u %s filesystem_error=%lu nonce_reserved=%u "
        "nonce_slot=%u passphrase_derived=%u\n"
        "supplicant=hostap-9c6ac75f731c state=%d error=%u %s completed=%u "
        "ignored_eapol=%lu\n"
        "auth_heap_used=%lu auth_heap_high=%lu queued_keys=%lu queued_tx=%lu "
        "m2_submitted=%lu\n"
        "eapol_tx_frames=%lu eapol_tx_body_bytes=%lu group_key_submitted=%lu "
        "group_reply_submitted=%lu\n"
        "group_updates=%lu last_ticks=%lu max_ticks=%lu\n",
        credential_result.error,
        wifi_credential_error_name(credential_result.error),
        (unsigned long)credential_result.filesystem_error,
        credential_result.reserved,
        credential_result.slot,
        credential_result.passphrase_derived,
        authentication.state,
        auth->error,
        wifi_auth_error_name(auth->error),
        authentication.completed,
        (unsigned long)authentication.dropped,
        (unsigned long)ff_wpa_heap_used(),
        (unsigned long)ff_wpa_heap_high(),
        (unsigned long)authentication.queued_keys,
        (unsigned long)authentication.queued_tx,
        (unsigned long)auth->m2_submitted,
        (unsigned long)connection_result->data_tx_frames,
        (unsigned long)connection_result->data_tx_bytes,
        (unsigned long)auth->group_keys_submitted,
        (unsigned long)auth->group2_submitted,
        (unsigned long)connection_result->group_updates,
        (unsigned long)connection_result->group_last_ticks,
        (unsigned long)connection_result->group_max_ticks);
  }
  const NetIpResult *ip_result = net_ip_result();
  if (ok) {
    ok = append_log(
        "keys_ready=%u key_mask=%u m4_submitted=%lu keys_submitted=%lu "
        "sync_submitted=%lu\n"
        "ip_started=%u dhcp_lease=%u dhcp_state=%u dhcp_before_stop=%u "
        "dhcp_states_seen=%04x ip_stopped=%u address_cleared=%u "
        "static_ip=%u ip_conflict=%u\n"
        "ip_rx_frames=%lu rx_bytes=%lu rx_dropped=%lu tx_queued=%lu "
        "tx_submitted=%lu tx_bytes=%lu tx_discarded=%lu tx_full=%lu "
        "tx_depth=%u tx_high=%u idle_arp_queued=%lu idle_arp_failed=%lu\n"
        "arp_received=%lu icmp_received=%lu udp_received=%lu mem_used=%lu "
        "mem_high=%lu pbuf_used=%lu pbuf_high=%lu udp_used=%lu "
        "timeouts_used=%lu\n",
        auth->keys_ready,
        auth->key_mask,
        (unsigned long)auth->m4_submitted,
        (unsigned long)connection_result->keys_submitted,
        (unsigned long)connection_result->sync_submitted,
        ip_result->started,
        ip_result->lease_obtained,
        ip_result->dhcp_state,
        ip_result->dhcp_state_before_stop,
        ip_result->dhcp_states_seen,
        ip_result->stopped,
        ip_result->address_cleared,
        ip_result->static_address,
        ip_result->address_conflict,
        (unsigned long)ip_result->rx_frames,
        (unsigned long)ip_result->rx_bytes,
        (unsigned long)ip_result->rx_dropped,
        (unsigned long)ip_result->tx_queued,
        (unsigned long)ip_result->tx_submitted,
        (unsigned long)ip_result->tx_bytes,
        (unsigned long)ip_result->tx_discarded,
        (unsigned long)ip_result->tx_full,
        ip_result->tx_depth,
        ip_result->tx_high,
        (unsigned long)ip_result->idle_announcements_queued,
        (unsigned long)ip_result->idle_announcements_failed,
        (unsigned long)ip_result->arp_received,
        (unsigned long)ip_result->icmp_received,
        (unsigned long)ip_result->udp_received,
        (unsigned long)ip_result->mem_used,
        (unsigned long)ip_result->mem_high,
        (unsigned long)ip_result->pbuf_used,
        (unsigned long)ip_result->pbuf_high,
        (unsigned long)ip_result->udp_used,
        (unsigned long)ip_result->timeouts_used);
  }
  const FtpResult *ftp = ftp_server_result();
  if (ok) {
    ok = append_log(
        "ftp_sessions=%lu logins=%lu login_failures=%lu commands=%lu "
        "malformed=%lu transfers=%lu aborts=%lu fs_errors=%lu stopped=%u\n"
        "ftp_read=%llu queued=%llu acked=%llu max_fs_ms=%lu "
        "skipped_entries=%lu\n",
        (unsigned long)ftp->sessions,
        (unsigned long)ftp->logins,
        (unsigned long)ftp->login_failures,
        (unsigned long)ftp->commands,
        (unsigned long)ftp->malformed,
        (unsigned long)ftp->transfers,
        (unsigned long)ftp->aborts,
        (unsigned long)ftp->fs_errors,
        ftp->stopped,
        (unsigned long long)ftp->file_read,
        (unsigned long long)ftp->queued,
        (unsigned long long)ftp->acked,
        (unsigned long)ftp->max_fs_ms,
        (unsigned long)ftp->skipped_entries);
  }
  if (ok) {
    ok = append_log("ftp_resume_prefix_copied=%llu\n",
                    (unsigned long long)ftp->prefix_copied);
  }
  if (ok) {
    ok = append_log(
        "ftp_writes_configured=%u unlocked=%u uploads=%lu received=%llu "
        "written=%llu synced=%llu retained_temps=%lu\n",
        ftp_native_config()->writes,
        ftp_native_config()->unlocked,
        (unsigned long)ftp->uploads,
        (unsigned long long)ftp->received,
        (unsigned long long)ftp->written,
        (unsigned long long)ftp->synced,
        (unsigned long)ftp->retained_temps);
  }
  if (ok) {
    ok = append_log(
        "attempts=%llu recent=%u rescans=%llu restarts=%llu input_error=%lu\n",
        (unsigned long long)attempt_count,
        attempt_kept,
        (unsigned long long)recovery.retries,
        (unsigned long long)recovery.restarts,
        (unsigned long)recovery_error);
  }
  if (ok) {
    ok = append_log(
        "attempt_resource_highwater_scope=boot; ring/fs=attempt "
        "recovery_data_discarded=%lu\n",
        (unsigned long)transport.recovery_discarded);
  }
  for (unsigned i = 0; ok && i < attempt_kept; ++i) {
    const Attempt *connection_result = recent_attempt(i);
    unsigned long long id =
        (unsigned long long)(attempt_count - attempt_kept + i);
    ok = append_log(
        "attempt_timing=%llu kind=%u started_ms=%llu ended_ms=%llu "
        "ready_ms=%llu wait_ms=%lu elapsed_ms=%llu\n",
        id,
        connection_result->kind,
        (unsigned long long)connection_result->started,
        (unsigned long long)connection_result->ended,
        (unsigned long long)connection_result->ready,
        (unsigned long)connection_result->wait_ms,
        (unsigned long long)(connection_result->ended -
                             connection_result->started));
    if (ok) {
      ok = append_log(
          "attempt=%llu radio=%u boot=%u session=%u served=%u clean=%u "
          "uploads=%lu written=%llu acked=%llu io_errors=%lu "
          "retained_temps=%lu\n",
          id,
          connection_result->radio,
          connection_result->boot,
          connection_result->session,
          connection_result->served,
          connection_result->clean,
          (unsigned long)connection_result->ftp.uploads,
          (unsigned long long)connection_result->ftp.written,
          (unsigned long long)connection_result->ftp.acked,
          (unsigned long)connection_result->ftp.io_errors,
          (unsigned long)connection_result->ftp.retained_temps);
    }
    if (ok) {
      ok = append_log(
          "attempt_resources=%llu mem_high=%lu pbuf_high=%lu tcp_high=%lu "
          "segments_high=%lu auth_high=%lu rx_ring_high=%lu fs_max_ms=%lu\n",
          id,
          (unsigned long)connection_result->mem_high,
          (unsigned long)connection_result->pbuf_high,
          (unsigned long)connection_result->tcp_high,
          (unsigned long)connection_result->segments_high,
          (unsigned long)connection_result->auth_high,
          (unsigned long)connection_result->ftp.rx_buffer_high,
          (unsigned long)connection_result->ftp.max_fs_ms);
    }
  }
  if (ok) {
    ok = append_log(
        "ftp_rx_buffer_high=%lu rx_refused=%lu rx_retries=%lu write_jobs=%lu "
        "write_ms=%llu\n",
        (unsigned long)ftp->rx_buffer_high,
        (unsigned long)ftp->rx_refused,
        (unsigned long)ftp->rx_retries,
        (unsigned long)ftp->write_jobs,
        (unsigned long long)ftp->write_ms);
  }
  const TcpDiagResult *tcp = tcp_diag_result();
  if (ok) {
    ok = append_log(
        "tcp_started=%u accepted=%u error=%u %s peer_fin=%u closing=%u done=%u "
        "stopped=%u secret_cleared=%u elapsed_ms=%lu\n"
        "stream_error=%u %s blocks=%lu bytes=%lu elapsed_ms=%lu minimum_ms=%lu "
        "done=%u\n"
        "tcp_received=%lu consumed=%lu queued=%lu acked=%lu refused=%lu "
        "busy=%lu pending=%u pending_high=%u\n"
        "tcp_rx_segments=%lu pcbs_used=%lu pcbs_high=%lu listeners=%lu "
        "segments_used=%lu segments_high=%lu\n",
        tcp->started,
        tcp->accepted,
        tcp->error,
        tcp_diag_error_name(tcp->error),
        tcp->peer_fin,
        tcp->closing,
        tcp->done,
        tcp->stopped,
        tcp->secret_cleared,
        (unsigned long)tcp->elapsed_ms,
        tcp->stream.error,
        test_stream_error_name(tcp->stream.error),
        (unsigned long)tcp->stream.blocks,
        (unsigned long)tcp->stream.bytes,
        (unsigned long)tcp->stream.elapsed_ms,
        (unsigned long)tcp->stream.minimum_ms,
        tcp->stream.done,
        (unsigned long)tcp->received,
        (unsigned long)tcp->consumed,
        (unsigned long)tcp->queued,
        (unsigned long)tcp->acked,
        (unsigned long)tcp->refused,
        (unsigned long)tcp->busy,
        tcp->pending,
        tcp->pending_high,
        (unsigned long)ip_result->tcp_received,
        (unsigned long)ip_result->tcp_used,
        (unsigned long)ip_result->tcp_high,
        (unsigned long)ip_result->tcp_listen_used,
        (unsigned long)ip_result->tcp_seg_used,
        (unsigned long)ip_result->tcp_seg_high);
  }
  char hash[65];
  for (unsigned i = 0; i < 32; ++i) {
    snprintf(hash + 2 * i, 3, "%02x", tcp->stream.digest[i]);
  }
  if (ok) {
    ok = append_log("stream_sha256=%s", hash);
  }
  if (!ok) {
    event_log(&runtime_log,
              LOG_WARN,
              "diagnostics",
              "Some diagnostic fields could not be formatted");
  }
  event_log(&runtime_log,
            LOG_DEBUG,
            "diagnostics",
            "END detailed diagnostics: %s",
            reason);
  event_log_diagnostics_end(&runtime_log);
}

static void log_ftp_events(void) {
  static uint64_t dropped;
  // Bounded dequeue in application context, never from raw TCP callbacks.
  // Queue overflow is visible; diagnostic logging cannot grow the queue.
  FtpEvent e;
  for (unsigned i = 0; i < 8 && ftp_event_pop(&e); ++i) {
    service_log_ftp(&runtime_log, &e);
  }
  uint64_t lost = ftp_event_dropped();
  if (lost != dropped) {
    event_log(&runtime_log,
              LOG_WARN,
              "logging",
              "FTP event queue full; %llu event(s) omitted",
              (unsigned long long)(lost - dropped));
  }
  dropped = lost;
}

int main(void) {
  platform_stage = "DISPLAY INIT";
  GFX_init(GFX_BGR565, GFX_BGR565, GFX_TOP_2D);
  consoleInit(GFX_LCD_BOT, NULL);
  platform_console_ready = true;
  ftp_native_workspace_init();
  log_native_init(pump);
  event_log(&runtime_log,
            LOG_INFO,
            "boot",
            "firmftp %s; console %s",
            FIRMFTP_BUILD_ID,
            model_name());
  boot_ticks = last_ticks = refresh = platform_ticks();
  previous_keys = REG_HID_PAD;
  ee_printf(
      "firmftp - %s\n%s\nModel: %s (MCU %u)\n"
      "%s\n",
      absent_ap_probe ? "absent AP test"
                      : (bad_pmk_probe ? "bad key test" : "FTP"),
      FIRMFTP_BUILD_ID,
      model_name(),
      (unsigned)MCU_getSystemModel(),
      absent_ap_probe ? "Passive scan / IP disabled"
                      : (bad_pmk_probe ? "WPA2 rejection test / IP disabled"
                                       : "Wi-Fi / IPv4 / TCP  IP: --"));
  ee_printf(
      "\x1b[21;1HL+R: diagnostics (5s cooldown)\nSTART: power off  B: stop "
      "service\n");
  stage("DISPLAY OK", 0);
  diagnostics();
  wifi_secret_clear(io_buffer, sizeof(io_buffer));
  wifi_secret_clear(&settings, sizeof(settings));
  wifi_secret_clear(&saved_networks, sizeof(saved_networks));
  saved_networks_loaded = false;
  ftp_native_clear_credentials();
  log_native_flush(false);
  log_native_resume();
  ee_printf("\x1b[23;1HLog on top; START: safe shutdown\n");
  while (!exit_requested) {
    (void)pump();
    platform_delay_ms(5);
  }
  log_native_pause();
  for (unsigned i = 0; i < FTP_EVENT_CAPACITY / 8; ++i) {
    log_ftp_events();
  }
  log_diagnostics("exit", false);
  event_log(&runtime_log, LOG_INFO, "shutdown", "Shutting down");
  log_native_flush(true);
  stage("UNMOUNT", 0);
  if (mounted) {
    Result res = fUnmount(FS_DRIVE_SDMC);
    if (res) {
      platform_fault("SD_UNMOUNT");
    }
  }
  stage("POWER OFF", 0);
  cleanDCache();
  if (!I2C_writeRegIntSafe(I2C_DEV_CTR_MCU, MCU_REG_SYS_PWR, BIT(0))) {
    platform_fault("MCU_POWER_OFF");
  }
  platform_delay_ms(2000);
  platform_fault("POWER_OFF_TIMEOUT");
}
