#include "ff_wpa_port.h"
#include "app_ui.h"
#include "screenshot.h"
#include <stdlib.h>
#include "touch_native.h"
#include "ui_status_native.h"
#include "display_power.h"
#include "battery_guard.h"
#include "transfer_monitor.h"

/* SPDX-License-Identifier: GPL-3.0-only */
#include "runtime_stats.h"
#include <stdio.h>
#include <string.h>
#include "types.h"
#include "fs.h"
#include "ipc_handler.h"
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
#include "sd_eject.h"
#include "platform.h"
#include "new3ds.h"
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
#include "net_time.h"
#include "app_update.h"
#include "net_https.h"
#include "recovery.h"
#include "service_log.h"
#include "storage_timeout.h"
#include "build_id.h"
#include "app_diagnostics.h"
#include "app_network.h"
#include "app_radio.h"
#include "psa/crypto_extra.h"

enum {
  E_CONFIG = 200,
  E_ROOT = 202,
  E_SHORT_IO,
  E_STORAGE_BUSY = 206
};

// Attempt counters have one application owner. Like the previous history ring,
// they are initialized by ftp_native_workspace_init and survive reconnects.
static FTP_WORK AppLifecycle lifecycle;
static AppRadioState radio_state;
static bool shutdown_notice;
// Large application state shares the existing boot-cleared FCRAM arena.
// No access precedes ftp_native_workspace_init; reconnect never clears it.
static FTP_WORK AppNetwork network;
static FTP_WORK SdioResult sdio_result;
// ARM11-owned PIO radio state; no DMA or cross-CPU owner. The existing
// FCRAM arena is cleared before logging/network initialization.
static FTP_WORK RadioTransport transport;
static FTP_WORK RadioFirmware firmware;
static FTP_WORK WifiSession connection;
static FTP_WORK WifiAuth authentication;
static uint32_t firmware_io;
static uint8_t failed_blob;
static bool mounted;
static bool ipc_started, sd_removed;
static uint32_t ui_stage_result;
static FTP_WORK AppUiSnapshot ui_snapshot;
static FTP_WORK TransferMonitor transfer_monitor;
static AppUiSettings ui_settings;
static SettingsValues saved_preferences;
static FTP_WORK SettingsLogin pending_login;
static bool preferences_initialized;
// Set only by the local save-and-poweroff confirmation. An accepted save keeps
// its existing IPC lifetime; cancellation clears only this subsequent action.
static bool shutdown_after_save;
static AppUiSystemStatus ui_system_status;
static DisplayPower display_power;
static uint32_t ui_milliseconds(void);
static bool config_read_ok;
static ConfigIssue config_issue;
static bool storage_ready;
static bool exit_requested;
static bool emergency_shutdown;
// Low-battery policy state. The emergency flag is consumed by the next pump,
// which then follows the same path as a held POWER button.
static BatteryGuard battery_guard;
static bool battery_emergency;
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
static uint32_t ui_milliseconds(void) {
  return (uint32_t)(elapsed_ticks / platform_ticks_per_ms());
}
static void ui_flush(
    int x, int y, int width, int height, const uint16_t *pixels) {
  uint16_t *frame = GFX_getBuffer(GFX_LCD_BOT, GFX_SIDE_LEFT);
  for (int row = 0; row < height; ++row) {
    for (int col = 0; col < width; ++col) {
      frame[(x + col) * 240 + 239 - (y + row)] = pixels[row * width + col];
    }
  }
  flushDCacheRange(frame, 320u * 240u * sizeof(*frame));
}
static void ui_log_flush(
    int x, int y, int width, int height, const uint16_t *pixels) {
  uint16_t *frame = GFX_getBuffer(GFX_LCD_TOP, GFX_SIDE_LEFT);
  for (int row = 0; row < height; ++row) {
    for (int col = 0; col < width; ++col) {
      frame[(x + col) * 240 + 239 - (y + row)] = pixels[row * width + col];
    }
  }
  flushDCacheRange(frame, 400u * 240u * sizeof(*frame));
}
// Translate diagnostic stages for the dashboard without changing recovery or
// storage policy. A timeout is not proof of a bad password; keep advice
// neutral.
static void ui_describe_status(bool failed) {
  char settings_hint[112];
  const char *message = "Starting...";
  const char *guidance = "Preparing Wi-Fi and the SD card.";
  if (exit_requested) {
    message = "Shutting down...";
    guidance = "Saving and closing files.\nKeep the SD card inserted.";
  } else if (failed) {
    message = "Service stopped";
    guidance = "Open Server details for the error.\nUse Server > Power off.";
    if (strstr(platform_stage, "SD MOUNT")) {
      message = "SD card unavailable";
      guidance =
          "Power off, then check the SD card.\nKeep it inserted while running.";
    } else if (strstr(platform_stage, "ROOT")) {
      message = "Folder unavailable";
      guidance = "Check that the SD card is inserted and readable.";
    } else if (strstr(platform_stage, "TIMEZONE")) {
      message = "Time zone unavailable";
      guidance = "Check timezone in firmftp.ini.\nTry UTC, then restart.";
    } else if (strstr(platform_stage, "CONFIG READ")) {
      message = "Settings unavailable";
      guidance = "Check 3ds/firmftp/firmftp.ini\non the SD card, then restart.";
    } else if (strstr(platform_stage, "CONFIG")) {
      message = "Check settings";
      guidance = "Check firmftp.ini on the SD card.\nThen restart.";
      if (config_issue.problem) {
        if (config_issue.line) {
          snprintf(settings_hint,
                   sizeof(settings_hint),
                   "firmftp.ini line %u\n%s",
                   config_issue.line,
                   config_issue.problem);
        } else {
          snprintf(settings_hint,
                   sizeof(settings_hint),
                   "Check firmftp.ini\n%s",
                   config_issue.problem);
        }
        guidance = settings_hint;
      }
    } else if (strstr(platform_stage, "SYSTEM NETWORKS")) {
      message = "Wi-Fi settings unavailable";
      guidance =
          "Check networks in System Settings,\nor set Wi-Fi in firmftp.ini.";
    } else if (strstr(platform_stage, "AUTH INPUT")) {
      message = "Wi-Fi setup failed";
      guidance = "Open Server details for the error.\nUse Server > Power off.";
      if (network.credentials.error == WIFI_CREDENTIAL_FORMAT ||
          network.credentials.error == WIFI_CREDENTIAL_PASSPHRASE) {
        guidance = network.settings.wifi.ssid_length
                       ? "Check Wi-Fi settings in firmftp.ini.\nThen restart."
                       : "Check networks in System Settings.\nThen restart.";
      }
    } else if (strstr(platform_stage, "FW LOAD")) {
      message = "Wi-Fi firmware unavailable";
      guidance =
          "Open Server details for the error.\nSee the firmware setup guide.";
    } else if (strstr(platform_stage, "STORAGE")) {
      message = "Storage unavailable";
      guidance =
          "Use Server > Power off.\nCheck the SD card before "
          "restarting.";
    } else if (strstr(platform_stage, "RADIO") ||
               strstr(platform_stage, "NETWORK")) {
      message = "Wi-Fi stopped";
      guidance =
          "Open Server details for the error.\nPower off fully, then try "
          "again.";
    }
  } else if (!strcmp(platform_stage, "SD SPACE")) {
    message = "Reading SD capacity...";
    guidance = "Reading card capacity.\nLarge cards can take a moment.";
  } else if (ui_snapshot.ready) {
    message = "Ready to connect";
    guidance = "Connect an FTP client using\nthe address and login details.";
  } else if (strstr(platform_stage, "SEEK") ||
             strstr(platform_stage, "RESTART WAIT")) {
    message = "Reconnecting...";
    guidance = "Retrying automatically.\nCheck that your access point is on.";
    if (connection.result.error == WIFI_AUTH_FAILED ||
        connection.result.error == WIFI_AUTH_TIMEOUT ||
        connection.result.error == WIFI_EAPOL_TIMEOUT) {
      message = "Wi-Fi connection failed";
      guidance = "Check Wi-Fi settings and signal.\nRetrying automatically.";
    } else if (connection.result.error == WIFI_DHCP_TIMEOUT) {
      message = "No network address";
      guidance = "Check the router's DHCP settings.\nRetrying automatically.";
    } else if (connection.result.error == NET_IP_CONFLICT) {
      message = "Address already in use";
      guidance = "Check this network's IP settings.\nRetrying automatically.";
    }
  } else if (strstr(platform_stage, "SCAN")) {
    message = "Searching for Wi-Fi...";
    guidance =
        "Looking for a configured network.\nCheck that your access point is "
        "on.";
  } else if (strstr(platform_stage, "DHCP")) {
    message = "Getting an address...";
    guidance = "Waiting for the router.\nRetries are automatic.";
  } else if (strstr(platform_stage, "STATIC IP")) {
    message = "Checking address...";
    guidance = "Checking the configured address.\nPlease wait.";
  } else if (strstr(platform_stage, "EAPOL") ||
             strstr(platform_stage, "ASSOC") || strstr(platform_stage, "WPA") ||
             strstr(platform_stage, "CONFIGURE")) {
    message = "Connecting to Wi-Fi...";
    guidance = "Checking the connection.\nRetries are automatic.";
  } else if (strstr(platform_stage, "SERVICE STOPPED")) {
    message = "Server stopped";
    guidance = "Use Server > Power off.\nLaunch firmftp again to reconnect.";
  }
  snprintf(ui_snapshot.status, sizeof(ui_snapshot.status), "%s", message);
  snprintf(ui_snapshot.guidance, sizeof(ui_snapshot.guidance), "%s", guidance);
}

// Apply the saved battery options to the reading just sampled. Until the
// configuration has loaded there is no policy to apply; the alarm stays
// latched in the sampler and is evaluated with the first later reading.
static void battery_controls(void) {
  if (!preferences_initialized || emergency_shutdown) {
    return;
  }
  const BatteryReading reading = {
      .valid = ui_system_status.battery_valid,
      .percent = ui_system_status.battery_percent,
      .charging = ui_system_status.charging,
      .alarm = ui_status_native_take_battery_alarm(),
  };
  const BatteryPolicy policy = {
      .lock_enabled = saved_preferences.low_battery_lock != 0,
      .drain_enabled = saved_preferences.critical_battery_drain != 0,
  };
  switch (battery_guard_update(&battery_guard, &reading, &policy)) {
    case BATTERY_GUARD_LOCK:
      ftp_native_battery_lock(true);
      event_log(&runtime_log,
                LOG_WARN,
                "power",
                "Battery low. File changes are locked until charging; active "
                "operations may finish");
      break;
    case BATTERY_GUARD_UNLOCK:
      ftp_native_battery_lock(false);
      event_log(&runtime_log,
                LOG_INFO,
                "power",
                ftp_native_config()->always_writable
                    ? "Battery lock released; file changes are allowed"
                    : "Battery lock released; choose Allow changes to resume");
      break;
    case BATTERY_GUARD_CRITICAL:
      event_log(&runtime_log,
                LOG_WARN,
                "power",
                "Battery critical. Closing files and powering off");
      battery_emergency = true;
      break;
    default:
      break;
  }
}

static void ui_update(void) {
  const FtpConfig *config = ftp_native_config();
  const FtpResult *ftp = ftp_server_result();
  const uint8_t *ip = net_ip_result()->lease;
  // Only the serving loop may refresh the cached SD counters, and only when
  // neither asynchronous filesystem owner has a pending job. Other states
  // display the last sample without competing with configuration/NAND IPC.
  int timezone_minutes = config ? config->timezone_offset_minutes : 0;
  int64_t utc;
  int32_t offset_seconds;
  if (config && config->zone && clock_native_utc(&utc) &&
      timezone_offset(config->zone, utc, &offset_seconds)) {
    timezone_minutes = offset_seconds / 60;
  }
  ui_status_native_sample(ui_milliseconds(),
                          timezone_minutes,
                          ftp->running && !exit_requested &&
                              ftp_native_storage_safe() &&
                              !log_native_storage_busy(),
                          &ui_system_status);
  battery_controls();
  if (!exit_requested && !strstr(platform_stage, "FAIL") &&
      !strstr(platform_stage, "SAFE STOP")) {
    if (connection.link && connection.result.error == WIFI_OK &&
        connection.result.associated) {
      ui_system_status.wifi = APP_UI_WIFI_CONNECTED;
      ui_system_status.signal_valid =
          connection.result.signal_valid &&
          (uint32_t)(connection.clock_ms - connection.result.signal_ms) <=
              15000;
      ui_system_status.signal_dbm = connection.result.signal_dbm;
    } else if (strstr(platform_stage, "SCAN") ||
               strstr(platform_stage, "SEEK")) {
      ui_system_status.wifi = APP_UI_WIFI_SEARCHING;
    } else if (connection.link) {
      ui_system_status.wifi = APP_UI_WIFI_CONNECTING;
    }
  }
  app_ui_system_present(&ui_system_status);
  memset(&ui_snapshot, 0, sizeof(ui_snapshot));
  ui_snapshot.low_battery = ui_system_status.battery_valid &&
                            ui_system_status.battery_percent <= 10 &&
                            !ui_system_status.charging;
  ui_snapshot.battery_locked = ftp_native_battery_locked();
  if (display_power_warning(&display_power,
                            ui_system_status.battery_valid,
                            ui_system_status.battery_percent,
                            ui_system_status.charging,
                            ftp->transferring)) {
    event_log(&runtime_log,
              LOG_WARN,
              "power",
              "Low battery during transfer. Connect the charger.");
  }
  bool failed =
      strstr(platform_stage, "FAIL") || strstr(platform_stage, "SAFE STOP");
  ui_snapshot.ready = ftp->running && !exit_requested && !failed;
  ui_snapshot.failed = failed;
  static_assert(APP_UI_TIME_SOURCES == NET_TIME_SOURCES,
                "UI must offer every time service");
  for (unsigned source = 0; source < NET_TIME_SOURCES; ++source) {
    AppUiTimeSource *choice = &ui_snapshot.time_sources[source];
    snprintf(choice->name,
             sizeof(choice->name),
             "%s",
             net_time_source_name((NetTimeSource)source));
    snprintf(choice->host,
             sizeof(choice->host),
             "%s",
             net_time_source_host((NetTimeSource)source));
    choice->available =
        ui_snapshot.ready &&
        net_time_available(ui_milliseconds(), (NetTimeSource)source);
  }
  const AppUpdateResult *update = app_update_result();
  ui_snapshot.update_check_available = ui_snapshot.ready && update->can_check;
  ui_snapshot.update_install_available =
      ui_snapshot.ready && update->can_install;
  ui_snapshot.update_busy = update->state == UPDATE_CHECKING ||
                            update->state == UPDATE_DOWNLOADING ||
                            update->state == UPDATE_WAIT_STORAGE ||
                            update->state == UPDATE_INSTALLING;
  switch (update->state) {
    case UPDATE_CHECKING:
      ui_snapshot.update_phase = APP_UI_UPDATE_CHECKING;
      break;
    case UPDATE_AVAILABLE:
      ui_snapshot.update_phase = APP_UI_UPDATE_AVAILABLE;
      break;
    case UPDATE_CURRENT:
      ui_snapshot.update_phase = APP_UI_UPDATE_CURRENT;
      break;
    case UPDATE_DOWNLOADING:
      ui_snapshot.update_phase = APP_UI_UPDATE_DOWNLOADING;
      break;
    case UPDATE_WAIT_STORAGE:
    case UPDATE_INSTALLING:
      ui_snapshot.update_phase = APP_UI_UPDATE_INSTALLING;
      break;
    case UPDATE_INSTALLED:
      ui_snapshot.update_phase = APP_UI_UPDATE_INSTALLED;
      break;
    case UPDATE_FAILED:
      ui_snapshot.update_phase = APP_UI_UPDATE_FAILED;
      break;
    case UPDATE_CANCELLED:
      ui_snapshot.update_phase = APP_UI_UPDATE_CANCELLED;
      break;
    default:
      ui_snapshot.update_phase = APP_UI_UPDATE_IDLE;
      break;
  }
  ui_snapshot.update_received_bytes = update->received_bytes;
  ui_snapshot.update_total_bytes = update->total_bytes;
  snprintf(ui_snapshot.update_status,
           sizeof(ui_snapshot.update_status),
           "%s",
           update->message);
  snprintf(ui_snapshot.update_version,
           sizeof(ui_snapshot.update_version),
           "%s",
           update->version);
  snprintf(ui_snapshot.update_path,
           sizeof(ui_snapshot.update_path),
           "%s",
           update->path);
  const NetTimeResult *time_result = net_time_result();
  ui_snapshot.time_sync_busy = time_result->state == NET_TIME_RESOLVING ||
                               time_result->state == NET_TIME_WAITING ||
                               time_result->state == NET_TIME_RECEIVED;
  ui_snapshot.time_phase =
      ui_snapshot.time_sync_busy                 ? APP_UI_TIME_BUSY
      : time_result->state == NET_TIME_SYNCED    ? APP_UI_TIME_SYNCED
      : time_result->state == NET_TIME_IDLE      ? APP_UI_TIME_IDLE
      : time_result->state == NET_TIME_CANCELLED ? APP_UI_TIME_IDLE
                                                 : APP_UI_TIME_FAILED;
  ui_snapshot.time_source = (uint8_t)time_result->source;
  // Empty until the first request; the views supply their own idle wording.
  snprintf(ui_snapshot.time_sync_status,
           sizeof(ui_snapshot.time_sync_status),
           "%s",
           time_result->message ? time_result->message : "");
  if (config) {
    ui_snapshot.port = config->port;
    ui_snapshot.writes_allowed = ui_snapshot.ready && config->unlocked;
    ui_snapshot.writes_configured = config->writes;
    ui_snapshot.always_writable = config->always_writable;
    snprintf(
        ui_snapshot.username, sizeof(ui_snapshot.username), "%s", config->user);
    snprintf(ui_snapshot.root, sizeof(ui_snapshot.root), "%s", config->root);
    if (net_ip_mdns_result()->state == NET_MDNS_READY) {
      snprintf(ui_snapshot.hostname,
               sizeof(ui_snapshot.hostname),
               "%s.local",
               config->mdns_hostname);
    }
  }
  size_t network_length = 0;
  for (unsigned i = 0; i < network.wifi.ssid_length && i < 32; ++i) {
    unsigned byte = network.wifi.ssid[i];
    if (byte >= 32 && byte <= 126) {
      ui_snapshot.network[network_length++] = (char)byte;
    } else {
      network_length +=
          (size_t)snprintf(ui_snapshot.network + network_length,
                           sizeof(ui_snapshot.network) - network_length,
                           "\\x%02X",
                           byte);
    }
  }
  ui_snapshot.network[network_length] = 0;
  if (ui_snapshot.ready) {
    snprintf(ui_snapshot.address,
             sizeof(ui_snapshot.address),
             "%u.%u.%u.%u",
             ip[0],
             ip[1],
             ip[2],
             ip[3]);
  }
  ui_describe_status(failed);
  snprintf(
      ui_snapshot.build, sizeof(ui_snapshot.build), "%s", FIRMFTP_BUILD_ID);
  snprintf(ui_snapshot.stage, sizeof(ui_snapshot.stage), "%s", platform_stage);
  ui_snapshot.stage_result = ui_stage_result;
  snprintf(ui_snapshot.radio,
           sizeof(ui_snapshot.radio),
           "%s",
           sdio_error_name(sdio_result.error));
  snprintf(ui_snapshot.last_step,
           sizeof(ui_snapshot.last_step),
           "%s",
           wifi_stage_name(connection.result.stage));
  static FTP_WORK FtpClientView client_view;
  static_assert(APP_UI_MAX_CLIENTS >= FTP_MAX_SESSIONS,
                "UI must represent every configured connection");
  ui_snapshot.client_count = 0;
  for (unsigned slot = 0; slot < FTP_MAX_SESSIONS; ++slot) {
    if (!ftp_server_client_view(slot, &client_view)) {
      continue;
    }
    AppUiTransfer *transfer = &ui_snapshot.clients[ui_snapshot.client_count++];
    transfer_monitor_client(
        &transfer_monitor, slot, &client_view, ui_milliseconds(), transfer);
  }
  ui_snapshot.recent_count = transfer_monitor.recent_count;
  memcpy(
      ui_snapshot.recent, transfer_monitor.recent, sizeof(ui_snapshot.recent));
  app_ui_present(&ui_snapshot);
}
static void log_diagnostics(const char *reason, bool force);
static LogDiagnosticTrigger diagnostic_trigger;
static void log_ftp_events(void);
static void stage_level(const char *name, uint32_t code, LogLevel level) {
  platform_stage = name;
  ui_stage_result = code;
  event_log(&runtime_log,
            level,
            "state",
            "%s (result %lu)",
            name,
            (unsigned long)code);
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

// File logging is configured once per boot. Endpoints may already have
// changed during a reconnect, so compare against the current native listener
// configuration rather than promising that an old address/port is still live.

// Settings publication and service restart are separate phases. Wi-Fi continues
// ticking FTP while stopped sessions drain their accepted storage operations.
static bool ftp_settings_applying, ftp_settings_was_running;
static uint32_t ftp_settings_started;
static FTP_WORK SettingsValues previous_server_settings;

static void read_server_settings(SettingsValues *values) {
  const FtpConfig *ftp = ftp_native_config();
  values->port = ftp->port;
  values->passive_first = ftp->first;
  values->passive_last = ftp->last;
  values->max_sessions = ftp->sessions;
  snprintf(values->mdns_hostname,
           sizeof(values->mdns_hostname),
           "%s",
           ftp->mdns_hostname);
}
static bool settings_need_ftp_restart(const SettingsValues *values) {
  SettingsValues active = {0};
  read_server_settings(&active);
  return settings_ftp_restart_required(values, &active);
}
static void settings_ftp_poll(void) {
  if (!ftp_settings_applying) {
    return;
  }
  if (exit_requested) {
    // The ordinary shutdown path retains/drains the same owners.
    ftp_settings_applying = ui_settings.saving = false;
    return;
  }
  if (!ftp_server_drained() || !ftp_native_storage_safe()) {
    if ((uint32_t)(ui_milliseconds() - ftp_settings_started) >=
        STORAGE_CHAIN_TIMEOUT_MS) {
      ftp_settings_applying = ui_settings.saving = false;
      ui_settings.dirty = true;
      snprintf(ui_settings.status,
               sizeof(ui_settings.status),
               "Saved. FTP cleanup stalled.\nPower off safely.");
    }
    return;
  }
  ftp_native_set_server_settings(&saved_preferences);
  bool restart = ftp_settings_was_running && net_ip_result()->ready;
  bool success = !restart || ftp_server_restart(ui_milliseconds(),
                                                ftp_native_config(),
                                                ftp_native_storage(0));
  if (!success) {
    // Keep the saved INI, but restore the working endpoint when rebinding
    // fails. No filesystem owner or radio state is reset to retry a listener.
    ftp_native_set_server_settings(&previous_server_settings);
    bool restored = ftp_server_restart(
        ui_milliseconds(), ftp_native_config(), ftp_native_storage(0));
    ui_settings.dirty = true;  // Save remains available for a deliberate retry.
    snprintf(ui_settings.status,
             sizeof(ui_settings.status),
             restored ? "Saved. Old FTP settings active.\nTry Save again."
                      : "Saved. FTP unavailable.\nTry Save again.");
  } else {
    snprintf(ui_settings.status,
             sizeof(ui_settings.status),
             "Saved. FTP settings active.");
  }
  ftp_settings_applying = ui_settings.saving = false;
}
static void settings_ftp_apply(void) {
  if (!settings_need_ftp_restart(&saved_preferences) || shutdown_after_save ||
      exit_requested) {
    return;
  }
  read_server_settings(&previous_server_settings);
  ftp_settings_was_running = ftp_server_result()->running;
  ftp_settings_started = ui_milliseconds();
  ftp_settings_applying = ui_settings.saving = true;
  ftp_server_stop();
  snprintf(ui_settings.status,
           sizeof(ui_settings.status),
           "Applying FTP settings...");
}

// Recheck the owner, never the last 250 ms UI snapshot. A transfer can start
// after the tap or while an accepted settings save is draining.
static void request_shutdown(void) {
  if (exit_requested) {
    return;
  }
  if (!ftp_server_result()->transferring) {
    exit_requested = true;
    return;
  }
  app_ui_confirm_interruption();
}

// Apply only after a successful save or initial configuration. The hardware
// transition is synchronous and owns no sockets or storage buffers.
static bool apply_performance(bool requested) {
  if (!new3ds_active()) {
    return true;
  }
  bool applied = new3ds_apply_boost(requested);
  event_log(&runtime_log,
            applied ? LOG_DEBUG : LOG_WARN,
            "system",
            "New 3DS: %u MHz, L2 %s (boost requested: %s)",
            new3ds_high_clock() ? 804u : 268u,
            !new3ds_l2_available() ? "unavailable"
            : new3ds_l2_enabled()  ? "on"
                                   : "off",
            requested ? "on" : "off");
  return applied;
}

static void settings_controls(AppUiAction action) {
  bool confirmed =
      action == APP_UI_CONFIRM_FTP_SAVE && ui_settings.confirm_ftp_restart;
  if (action == APP_UI_CANCEL_FTP_SAVE || confirmed) {
    ui_settings.confirm_ftp_restart = false;
  }
  if (confirmed) {
    action = APP_UI_SAVE_SETTINGS;
  }
  settings_ftp_poll();
  if (action == APP_UI_CANCEL_SHUTDOWN) {
    shutdown_after_save = false;
  } else if (action == APP_UI_SAVE_AND_SHUTDOWN && preferences_initialized &&
             !exit_requested) {
    shutdown_after_save = true;
    action = APP_UI_SAVE_SETTINGS;
  }
  uint32_t result;
  if (settings_result_native(&result)) {
    ui_settings.saving = false;
    if (!result) {
      bool login_changed = pending_login.fields != 0;
      bool login_applied =
          !login_changed || ftp_native_set_login(&pending_login);
      if (login_changed && login_applied) {
        ftp_server_credentials_changed();
      }
      settings_erase(&pending_login, sizeof(pending_login));
      ftp_native_set_policy(ui_settings.values.write_protect != 0,
                            ui_settings.values.direct_uploads != 0);
      const SettingsValues *values = &ui_settings.values;
      log_native_apply(values->scrollback_bytes,
                       values->log_file,
                       values->log_file_max_bytes,
                       values->log_keep_files);
      const TimeZone *zone;
      bool zone_ok = timezone_load_native(values->timezone, &zone);
      if (zone_ok) {
        ftp_native_set_timezone(values, zone);
        clock_native_apply_timezone(zone, values->timezone_offset_minutes);
      } else {
        event_log(
            &runtime_log, LOG_ERROR, "settings", "Saved timezone unavailable");
      }
      bool performance_ok =
          values->new3ds_boost == saved_preferences.new3ds_boost ||
          apply_performance(values->new3ds_boost);
      saved_preferences = *values;
      ui_settings.dirty = false;
      snprintf(ui_settings.status,
               sizeof(ui_settings.status),
               "%s",
               !performance_ok ? "Saved. Performance unavailable."
               : !zone_ok      ? "Saved. Timezone unavailable."
               : login_changed
                   ? (login_applied ? "Saved.\nNew logins updated."
                                    : "Saved.\nRestart to use login.")
                   : "Saved. Settings active.");
      settings_ftp_apply();
      event_log(&runtime_log, LOG_INFO, "settings", "Settings saved");
      if (shutdown_after_save) {
        shutdown_after_save = false;
        request_shutdown();
        // Restarting FTP here would interrupt the very transfer we asked
        // about. Keep the saved endpoint available for an explicit retry.
        if (!exit_requested && settings_need_ftp_restart(&saved_preferences)) {
          ui_settings.dirty = true;
          snprintf(ui_settings.status,
                   sizeof(ui_settings.status),
                   "Saved. Save again to apply FTP changes.");
        }
      }
    } else {
      log_native_cancel();
      shutdown_after_save = false;
      snprintf(ui_settings.status,
               sizeof(ui_settings.status),
               "Save failed (%lu).\nChanges not saved.",
               (unsigned long)result);
      event_log(&runtime_log,
                LOG_ERROR,
                "settings",
                "Save failed (result %lu)",
                (unsigned long)result);
    }
  }
  if (exit_requested) {
    shutdown_after_save = false;
    settings_erase(&pending_login, sizeof(pending_login));
    SettingsLogin discarded;
    (void)app_ui_take_login(&discarded);
    settings_erase(&discarded, sizeof(discarded));
  }
  if (!preferences_initialized || exit_requested || ui_settings.saving ||
      (ui_settings.confirm_ftp_restart && !confirmed)) {
    app_ui_settings_present(&ui_settings);
    return;
  }
  if (shutdown_after_save && !ui_settings.dirty) {
    shutdown_after_save = false;
    request_shutdown();
    app_ui_settings_present(&ui_settings);
    return;
  }
  bool changed = true;
  switch (action) {
    case APP_UI_EDIT_LOGIN: {
      SettingsLogin edit = {0};
      if (app_ui_take_login(&edit) && settings_login_valid(&edit)) {
        if (edit.fields & SETTINGS_USERNAME) {
          settings_erase(pending_login.username,
                         sizeof(pending_login.username));
          memcpy(pending_login.username, edit.username, sizeof(edit.username));
        }
        if (edit.fields & SETTINGS_PASSWORD) {
          settings_erase(pending_login.password,
                         sizeof(pending_login.password));
          memcpy(pending_login.password, edit.password, sizeof(edit.password));
        }
        pending_login.fields |= edit.fields;
      }
      settings_erase(&edit, sizeof(edit));
      break;
    }
    case APP_UI_EDIT_SETTINGS: {
      SettingsValues edited;
      if (app_ui_take_settings(&edited) && settings_values_valid(&edited)) {
        ui_settings.values = edited;
      } else {
        changed = false;
      }
      break;
    }
    case APP_UI_WRITE_PROTECT:
      ui_settings.values.write_protect = !ui_settings.values.write_protect;
      break;
    case APP_UI_UPLOAD_MODE:
      ui_settings.values.direct_uploads = !ui_settings.values.direct_uploads;
      break;
    case APP_UI_FILE_TOGGLE:
      ui_settings.values.log_file = !ui_settings.values.log_file;
      break;
    case APP_UI_DISPLAY_LEVEL:
      ui_settings.values.display_level =
          (ui_settings.values.display_level + 1) % 4;
      break;
    case APP_UI_FILE_LEVEL:
      ui_settings.values.file_level = (ui_settings.values.file_level + 1) % 4;
      break;
    default:
      changed = false;
      break;
  }
  if (changed) {
    if (!display_power.off && !display_power.dimmed) {
      brightness_apply_native(brightness_luminance(
          ui_settings.values.brightness, ui_settings.brightness));
    }
    event_log_levels(&runtime_log,
                     ui_settings.values.display_level,
                     ui_settings.values.file_level);
    // Like the levels, a theme is previewed at once and kept by Save.
    app_ui_log_theme(ui_settings.values.log_theme);
    ui_settings.dirty = pending_login.fields ||
                        memcmp(&saved_preferences,
                               &ui_settings.values,
                               sizeof(saved_preferences)) != 0 ||
                        settings_need_ftp_restart(&ui_settings.values);
    snprintf(
        ui_settings.status,
        sizeof(ui_settings.status),
        "%s",
        settings_need_ftp_restart(&ui_settings.values) && ui_settings.dirty
            ? "Unsaved changes.\nSave to restart FTP."
        : pending_login.fields ? "Unsaved login.\nSave to apply."
        : settings_apply_on_save(&ui_settings.values, &saved_preferences) ||
                ui_settings.values.write_protect !=
                    saved_preferences.write_protect ||
                ui_settings.values.direct_uploads !=
                    saved_preferences.direct_uploads
            ? "Unsaved changes.\nSave to apply."
        : ui_settings.dirty ? "Unsaved changes.\nActive now; save to keep."
                            : "No unsaved changes.");
  }
  if (action == APP_UI_SAVE_SETTINGS && ui_settings.dirty) {
    // NAND/configuration access occurs outside normal service. Do not start a
    // local save while those synchronous owners or a shutdown are active.
    if (!settings_ports_valid(&ui_settings.values)) {
      shutdown_after_save = false;
      snprintf(ui_settings.status,
               sizeof(ui_settings.status),
               "Invalid ports: ordered, 1-256; enough for sessions; exclude "
               "FTP port.");
    } else if (!confirmed && !shutdown_after_save &&
               ftp_server_result()->running &&
               settings_need_ftp_restart(&ui_settings.values)) {
      ui_settings.confirm_ftp_restart = true;
      ui_settings.restart_clients = 0;
      static FTP_WORK FtpClientView client;
      for (unsigned slot = 0; slot < FTP_MAX_SESSIONS; ++slot) {
        ui_settings.restart_clients += ftp_server_client_view(slot, &client);
      }
    } else if (!log_native_prepare(ui_settings.values.scrollback_bytes,
                                   ui_settings.values.log_file)) {
      shutdown_after_save = false;
      snprintf(ui_settings.status,
               sizeof(ui_settings.status),
               "Log busy or low memory. Try again.");
    } else if (!settings_submit_login_native(&ui_settings.values,
                                             &pending_login)) {
      log_native_cancel();
      shutdown_after_save = false;
      snprintf(ui_settings.status,
               sizeof(ui_settings.status),
               "Storage busy. Try Save again.");
    } else {
      ui_settings.saving = true;
      snprintf(ui_settings.status,
               sizeof(ui_settings.status),
               "Saving to SD card...");
    }
  }
  snprintf(ui_settings.username,
           sizeof(ui_settings.username),
           "%s",
           pending_login.fields & SETTINGS_USERNAME
               ? pending_login.username
               : ftp_native_config()->user);
  app_ui_settings_present(&ui_settings);
}

// Diagnostics is a UI action; physical shoulders belong exclusively to tabs.
// Shutdown takes priority over a simultaneous snapshot.
static void poll_log_controls(bool diagnostics, uint32_t ms) {
  if (!exit_requested &&
      event_log_diagnostic_request(&diagnostic_trigger, diagnostics, ms)) {
    log_diagnostics("Local controls", true);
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

// UI and lwIP callbacks only stage work. RTC access stays here in application
// context, and START/link loss suppresses even a received-but-unapplied result.
static void time_controls(AppUiAction action) {
  static NetTimeState reported;
  uint32_t now = ui_milliseconds();
  if (exit_requested) {
    net_time_cancel();
  } else {
    net_time_poll(now);
    if (action == APP_UI_SYNC_TIME && ftp_server_result()->running) {
      unsigned choice = app_ui_time_source();
      if (choice < NET_TIME_SOURCES &&
          net_time_start(now, (NetTimeSource)choice)) {
        event_log(&runtime_log,
                  LOG_INFO,
                  "time",
                  "Syncing clock using %s",
                  net_time_source_name((NetTimeSource)choice));
      }
    }
    int64_t utc;
    if (net_time_take(&utc)) {
      net_time_applied(clock_native_set_utc(utc, now));
    }
  }
  const NetTimeResult *result = net_time_result();
  if (result->state != reported) {
    if (result->state == NET_TIME_SYNCED) {
      event_log(&runtime_log, LOG_INFO, "time", "Clock synced to UTC");
    } else if (result->state == NET_TIME_CLOCK_FAILED) {
      event_log(&runtime_log, LOG_ERROR, "time", "Clock update failed");
    } else if (result->state == NET_TIME_FAILED) {
      event_log(&runtime_log, LOG_WARN, "time", "%s", result->message);
    } else if (result->state == NET_TIME_CANCELLED) {
      event_log(&runtime_log, LOG_DEBUG, "time", "Time sync cancelled");
    }
    reported = result->state;
  }
}

static void update_controls(AppUiAction action) {
  static AppUpdateState reported;
  if (action == APP_UI_CHECK_UPDATE) {
    app_update_check();
  }
  if (action == APP_UI_INSTALL_UPDATE) {
    app_update_install();
  }
  if (action == APP_UI_CANCEL_UPDATE) {
    app_update_cancel();
  }
  int64_t utc = 0;
  (void)clock_native_utc(&utc);
  app_update_poll(ui_milliseconds(),
                  ftp_server_result()->running && net_ip_result()->ready,
                  exit_requested,
                  utc);
  const AppUpdateResult *update = app_update_result();
  if (update->state != reported) {
    if (update->state != UPDATE_IDLE && update->state != UPDATE_WAIT_STORAGE) {
      event_log(&runtime_log,
                update->state == UPDATE_FAILED ? LOG_WARN : LOG_INFO,
                "update",
                "%s",
                update->message);
    }
    reported = update->state;
  }
  // One line per verified connection, redirects included, so a saved log
  // shows which protocol and cipher the update server agreed to. The text
  // holds public parameters only.
  static char secured[72];
  const char *negotiated = net_https_negotiated();
  if (strcmp(secured, negotiated)) {
    snprintf(secured, sizeof(secured), "%s", negotiated);
    if (secured[0]) {
      event_log(&runtime_log, LOG_DEBUG, "update", "Secured with %s", secured);
    }
  }
}

// POWER_PRESS (~200 ms) is the cancellable UI gesture. By POWER_HELD (~3 s)
// the MCU can cut power even after release. Never wait for user input then.
static uint32_t button_events(void) {
  static bool home_held;
  uint32_t events = MCU_getIrqs(MCU_IRQ_HOME_PRESS | MCU_IRQ_HOME_RELEASE |
                                MCU_IRQ_POWER_PRESS | MCU_IRQ_POWER_HELD);
  if (home_held) {
    events &= ~MCU_IRQ_HOME_PRESS;
  }
  if (events & (MCU_IRQ_HOME_PRESS | MCU_IRQ_HOME_RELEASE)) {
    home_held = !(events & MCU_IRQ_HOME_RELEASE);
  }
  return events;
}

static void screenshot_controls(bool home, bool interactive, uint32_t now) {
  static uint8_t *queued;
  static size_t size;
  static uint32_t started;
  static bool saving;
  uint32_t result;
  if (saving && screenshot_result_native(&result)) {
    saving = false;
    if (!exit_requested) {
      app_ui_screenshot_notice(result ? "Screenshot save failed"
                                      : "Screenshot saved");
    }
  }
  if (!saving && !queued && interactive && !exit_requested &&
      app_ui_screenshot(home)) {
    queued = screenshot_encode(GFX_getBuffer(GFX_LCD_TOP, GFX_SIDE_LEFT),
                               GFX_getBuffer(GFX_LCD_BOT, GFX_SIDE_LEFT),
                               &size);
    if (!queued) {
      app_ui_screenshot_notice("Could not create screenshot");
      return;
    }
    started = now;
  }
  if (!queued) {
    return;
  }
  // Retry while FTP or logging owns PXI. Only an accepted command survives
  // shutdown, and its storage owner then releases the image on completion.
  if (exit_requested || (uint32_t)(now - started) >= 3000) {
    settings_erase(queued, size);
    free(queued);
    queued = NULL;
    if (!exit_requested) {
      app_ui_screenshot_notice("SD card busy or unavailable");
    }
  } else if (mounted && screenshot_submit_native(queued, size)) {
    queued = NULL;
    saving = true;
  }
}

// The hardware deadline runs independently of ARM11. Return cancellation to
// the current owner immediately, including during recovery or a normal exit.
// Keep polling accepted SD work while FTP closes its handles. Never start a
// second storage request from here or call back into the FTP tick.
static void emergency_poll(uint32_t ms) {
  if (!emergency_shutdown) {
    emergency_shutdown = exit_requested = true;
    shutdown_after_save = false;
    settings_erase(&pending_login, sizeof(pending_login));
    log_native_emergency(battery_emergency ? "battery critical" : "POWER held");
    net_time_cancel();
  }
  log_native_poll();
  app_update_poll(ms, false, true, 0);
  screenshot_controls(false, false, ms);
}

// Sampling the PXI status byte never takes the command channel. Return
// cancellation to the active owner instead of stopping FTP inside a callback.
static bool check_sd_removed(void) {
  if (!sd_removed && ipc_started && sd_eject_received()) {
    sd_removed = exit_requested = true;
    shutdown_after_save = false;
    settings_erase(&pending_login, sizeof(pending_login));
    log_native_sd_removed();
    net_time_cancel();
  }
  return sd_removed;
}

static bool pump(void) {
  uint32_t now = platform_ticks();
#ifdef FIRMFTP_RUNTIME_STATS
  runtime_loop(now);
#endif
  elapsed_ticks += (uint32_t)(now - last_ticks);
  last_ticks = now;
  uint32_t ms = ui_milliseconds();
  uint32_t buttons = emergency_shutdown ? 0 : button_events();
  if (check_sd_removed()) {
    emergency_shutdown |= (buttons & MCU_IRQ_POWER_HELD) != 0;
    log_native_poll();
    app_update_poll(ms, false, true, 0);
    screenshot_controls(false, false, ms);
    return true;
  }
  // The MCU's 0% alarm leaves as little time as a held POWER button.
  if (emergency_shutdown || battery_emergency ||
      (buttons & MCU_IRQ_POWER_HELD)) {
    emergency_poll(ms);
    return true;
  }
  uint32_t keys = REG_HID_PAD & 0xfffu;
  clock_native_poll(ms);
  TouchSample touch = touch_native_poll(ms);
  bool home = buttons & MCU_IRQ_HOME_PRESS;
  bool power_pressed = buttons & MCU_IRQ_POWER_PRESS;
  bool interactive = display_power_poll(
      &display_power,
      ms,
      keys || touch.pressed || home || power_pressed,
      preferences_initialized ? ui_settings.values.screen_timeout_seconds : 0,
      preferences_initialized
          ? brightness_luminance(ui_settings.values.brightness,
                                 ui_settings.brightness)
          : 64,
      ui_settings.brightness.minimum);
  if (power_pressed && !display_power.closed && !exit_requested) {
    // Wake directly into confirmation. Require fresh input for the choice.
    display_power.wait_release = true;
    interactive = false;
    app_ui_power_pressed(ftp_server_result()->transferring);
  }
  if (!interactive) {
    keys = 0;
    touch.pressed = false;
  }
  last_down = keys & ~previous_keys;
  previous_keys = keys;
  if (last_down) {
    ++input_count;
  }
  app_ui_touch(touch.pressed, touch.x, touch.y);
  app_ui_poll(keys, last_down, ms);
  if (app_ui_logs_focused()) {
    log_native_input(keys, last_down);
  } else {
    log_native_input(0, 0);
  }
  AppUiAction ui_action = app_ui_action();
  if (ui_action == APP_UI_SHUTDOWN) {
    request_shutdown();
  } else if (ui_action == APP_UI_CONFIRM_INTERRUPTION) {
    exit_requested = true;
  }
  if (ui_action == APP_UI_REVEAL && !exit_requested) {
    app_ui_password(ftp_native_config()->password);
  }

  log_native_poll();
  settings_controls(ui_action);
  time_controls(ui_action);
  update_controls(ui_action);
  screenshot_controls(home, interactive, ms);
  log_discovery();
  poll_log_controls(ui_action == APP_UI_DIAGNOSTICS,
                    (uint32_t)(elapsed_ticks / platform_ticks_per_ms()));
  if (exit_requested && !shutdown_notice) {
    shutdown_notice = true;
    event_log(&runtime_log, LOG_INFO, "service", "Stopping service");
  }
  log_ftp_events();
  // Shutdown stays authoritative throughout draining, including a UI unlock
  // queued in the same poll or after START is released.
  if (!exit_requested && ui_action == APP_UI_DISCONNECT) {
    unsigned slot;
    uint64_t id = app_ui_disconnect_target(&slot);
    bool closed = ftp_server_disconnect(slot, id);
    event_log(
        &runtime_log,
        LOG_INFO,
        "FTP",
        closed ? "Disconnected connection %u" : "Connection %u already closed",
        slot + 1);
  }
  if (!exit_requested && ui_action == APP_UI_LOCK &&
      ftp_server_result()->running && ftp_native_config()->unlocked &&
      !ftp_native_config()->always_writable) {
    ftp_native_lock_writes();
    event_log(&runtime_log,
              LOG_INFO,
              "FTP",
              "File changes locked; active operations may finish");
  }
  if (!exit_requested && ui_action == APP_UI_UNLOCK &&
      ftp_server_result()->running) {
    if (ftp_native_battery_locked()) {
      event_log(&runtime_log,
                LOG_WARN,
                "FTP",
                "File changes stay locked while the battery is low; connect "
                "the charger");
    } else {
      bool unlocked = ftp_upload_native_unlock();
      event_log(&runtime_log,
                unlocked ? LOG_INFO : LOG_WARN,
                "FTP",
                "Local write unlock %s (%s uploads)",
                unlocked ? "accepted" : "refused",
                ftp_native_config()->direct_uploads ? "direct" : "staged");
    }
  }
  if (platform_expired(now, refresh, 250u * platform_ticks_per_ms())) {
    refresh = now;
    ui_update();
  }
  if (exit_requested) {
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
    if (app_lifecycle_online(&lifecycle,
                             elapsed_ticks / platform_ticks_per_ms())) {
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

// Native progress, logging and cancellation run synchronously while credentials
// are prepared. No callbacks or pointers to this local descriptor are retained.
static AppNetworkHooks network_hooks(void) {
  return (AppNetworkHooks){&runtime_log, stage, stage_error, pump};
}

static bool prepare_network_credentials(void) {
  const AppNetworkHooks hooks = network_hooks();
  bool prepared = app_network_prepare(&network, &hooks);
  static bool touch_attempted;
  if (prepared && !touch_attempted) {
    touch_attempted = true;
    if (!native_touch_calibration.valid && !network.saved_loaded) {
      (void)touch_calibration_load_native(network.settings.nand_keys_path,
                                          pump);
    }
    if (!touch_native_init()) {
      event_log(
          &runtime_log, LOG_WARN, "input", "Touch unavailable; use buttons");
    }
  }
  return prepared;
}

static bool reload_settings(void);
static bool record_attempt(void) {
  const AppAttemptOutcome outcome = {
      .ended_ms = elapsed_ticks / platform_ticks_per_ms(),
      .radio = sdio_result.error,
      .boot = transport.result.error,
      .session = connection.result.error,
      .ftp = ftp_server_result(),
      .ip = net_ip_result(),
      .auth_heap_used = ff_wpa_heap_used(),
      .auth_heap_high = ff_wpa_heap_high(),
      .storage_safe = ftp_native_storage_safe(),
  };
  const AppAttemptRecord *record = app_lifecycle_record(&lifecycle, &outcome);
  if (emergency_shutdown || check_sd_removed()) {
    return record->clean;
  }
  event_log(&runtime_log,
            LOG_DEBUG,
            "recovery",
            "Attempt %llu ended: radio %s, scan %s, session %s; served %s, "
            "cleanup %s",
            (unsigned long long)(lifecycle.count - 1),
            sdio_error_name(record->radio),
            radio_error_name(record->boot),
            wifi_error_name(record->session),
            record->served ? "yes" : "no",
            record->clean ? "clean" : "FAILED");
  log_ftp_events();
  service_log_attempt(&runtime_log,
                      record->radio,
                      record->boot,
                      record->session,
                      connection.result.transport_error,
                      record->clean,
                      record->served,
                      ftp_native_memory());
  log_native_flush(false);
  return record->clean;
}

static bool retry_wait(RecoveryStep next, uint32_t *wait_ms) {
  stage(
      next.action == RECOVERY_RESCAN ? "SEEKING NETWORK" : "RADIO RESTART WAIT",
      0);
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
  *wait_ms = (platform_ticks() - start) / platform_ticks_per_ms();
  return !pump();
}

static uint64_t application_time_ms(void) {
  return elapsed_ticks / platform_ticks_per_ms();
}

static AppRadio radio_context(void) {
  return (AppRadio){
      .transport = &transport,
      .firmware = &firmware,
      .connection = &connection,
      .authentication = &authentication,
      .network = &network,
      .lifecycle = &lifecycle,
      .state = &radio_state,
  };
}

static AppRadioHooks radio_hooks(void) {
  return (AppRadioHooks){
      .network = network_hooks(),
      .radio_stage = network_stage,
      .session_stage = preflight_stage,
      .record_attempt = record_attempt,
      .retry_wait = retry_wait,
      .reload_settings = reload_settings,
      .now_ms = application_time_ms,
  };
}

static void radio_continue(const SdioLink *link,
                           const SdioResult *probe_result,
                           void *ctx) {
  (void)ctx;
  const AppRadio app = radio_context();
  const AppRadioHooks hooks = radio_hooks();
  app_radio_run(&app, &hooks, link, probe_result);
}

static bool configuration_defaulted;

static Result read_configuration_file(uint32_t capacity, uint32_t *size) {
  // ARM9 cannot access ARM11-mapped DSP constants. Keep this IPC path in AXI
  // writable data; other storage paths already live in stack/FCRAM buffers.
  static char path[] = "sdmc:/3ds/firmftp/firmftp.ini";
  configuration_defaulted = false;
  config_issue = (ConfigIssue){0};
  Result res = fOpen(handle, path, FA_READ | FA_OPEN_EXISTING);
  if (res == RES_FR_NO_FILE || res == RES_FR_NO_PATH) {
    *size = settings_default_config(io_buffer, capacity);
    configuration_defaulted = *size != 0;
    return configuration_defaulted ? RES_OK : RES_OUT_OF_RANGE;
  }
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
    radio_state.recovery_error = E_STORAGE_BUSY;
    stage_error("FAIL RECONNECT STORAGE", radio_state.recovery_error);
    return false;
  }
  if (exit_requested) {
    return false;
  }
  stage("RECONNECT CONFIG",
        lifecycle.recovery.retries + lifecycle.recovery.restarts);
  uint32_t n = 0;
  Result res = read_configuration_file(FF_CONFIG_MAX, &n);
  bool parsed = !res && firmftp_config_diagnose(
                            io_buffer, n, &network.settings, &config_issue);
  wifi_secret_clear(io_buffer, sizeof(io_buffer));
  if (!parsed) {
    radio_state.recovery_error = res ? res : E_CONFIG;
    stage_error("FAIL RECONNECT CONFIG", radio_state.recovery_error);
    return false;
  }
  if (!timezone_load_native(network.settings.ftp.timezone,
                            &network.settings.ftp.zone)) {
    stage_error("FAIL TIMEZONE", E_CONFIG);
    return false;
  }
  clock_native_timezone(network.settings.ftp.zone);
  clock_native_configure(network.settings.ftp.timezone_offset_minutes);
  network.wifi = network.settings.wifi;
  if (network.settings.ftp.memory ||
      !ftp_native_load(&network.settings.ftp, pump)) {
    radio_state.recovery_error = E_ROOT;
    stage_error("FAIL RECONNECT ROOT", radio_state.recovery_error);
    return false;
  }
  bool ready = prepare_network_credentials();
  firmftp_config_clear_key(&network.settings);
  wifi_secret_clear(&network.settings.ftp, sizeof(network.settings.ftp));
  return ready;
}

static void initialize_preferences(void) {
  if (preferences_initialized) {
    return;
  }
  log_native_pause();
  ui_settings.brightness =
      brightness_load_native(network.settings.nand_keys_path, pump);
  ui_settings.values = (SettingsValues){
      .screen_timeout_seconds = network.settings.screen_timeout_seconds,
      .new3ds_boost = network.settings.new3ds_boost,
      .low_battery_lock = network.settings.low_battery_lock,
      .critical_battery_drain = network.settings.critical_battery_drain,
      .log_theme = network.settings.log_theme,
      .brightness = network.settings.legacy_backlight
                        ? brightness_fraction(network.settings.legacy_backlight,
                                              ui_settings.brightness)
                        : network.settings.brightness,
      .passive_first = network.settings.ftp.first,
      .passive_last = network.settings.ftp.last,
      .display_level = network.settings.log_display_level,
      .file_level = network.settings.log_file_level,
      .port = network.settings.ftp.port,
      .log_file = network.settings.log_file,
      .log_file_max_bytes = network.settings.log_file_max_bytes,
      .log_keep_files = network.settings.log_keep_files,
      .write_protect = !network.settings.ftp.always_writable,
      .direct_uploads = network.settings.ftp.direct_uploads,
      .max_sessions = network.settings.ftp.sessions,
      .scrollback_bytes = network.settings.log_scrollback_bytes,
      .timezone_offset_minutes = network.settings.ftp.timezone_offset_minutes};
  snprintf(ui_settings.values.mdns_hostname,
           sizeof(ui_settings.values.mdns_hostname),
           "%s",
           network.settings.ftp.mdns_hostname);
  snprintf(ui_settings.values.timezone,
           sizeof(ui_settings.values.timezone),
           "%s",
           network.settings.ftp.timezone);
  saved_preferences = ui_settings.values;
  snprintf(ui_settings.username,
           sizeof(ui_settings.username),
           "%s",
           network.settings.ftp.user);
  ui_settings.performance_control = new3ds_l2_available();
  bool performance_ok = apply_performance(ui_settings.values.new3ds_boost);
  ui_settings.available = true;
  preferences_initialized = true;
  app_ui_log_theme(ui_settings.values.log_theme);
  if (!display_power.off) {
    brightness_apply_native(brightness_luminance(ui_settings.values.brightness,
                                                 ui_settings.brightness));
  }
  snprintf(
      ui_settings.status,
      sizeof(ui_settings.status),
      "%s",
      performance_ok ? "No unsaved changes." : "Performance mode unavailable.");
  if (!ui_settings.brightness.calibrated) {
    event_log(&runtime_log,
              LOG_WARN,
              "display",
              "LCD calibration unavailable; brightness limited to 20-64");
  }
  app_ui_settings_present(&ui_settings);
}

static bool storage_before(void) {
  stage("PXI", 0);
  PXI_init();
  ipc_started = true;
  stage("SD MOUNT", 0);
  uint32_t mount_started = platform_ticks();
  Result res = fMount(FS_DRIVE_SDMC);
  if (res) {
    stage_error("FAIL SD MOUNT", res);
    return false;
  }
  mounted = true;
  uint32_t mount_finished = platform_ticks();
  stage("SD SPACE", 0);
  bool dirty_on_mount = ui_status_native_prepare_space();
  if (exit_requested) {
    return false;
  }
  uint32_t space_finished = platform_ticks();
  stage("CONFIG READ", 0);
  uint32_t n = 0;
  res = read_configuration_file(FF_CONFIG_MAX, &n);
  if (res) {
    stage_error("FAIL CONFIG READ", res);
    return false;
  }
  unsigned parsed =
      firmftp_config_diagnose(io_buffer, n, &network.settings, &config_issue)
          ? 0
          : 1;
  network.wifi = network.settings.wifi;
  wifi_secret_clear(io_buffer, sizeof(io_buffer));
  if (parsed) {
    stage_error("FAIL CONFIG", E_CONFIG + parsed);
    return false;
  }
  uint32_t config_finished = platform_ticks();
  stage("EXPORT ROOT", 0);
  if (!ftp_native_sd_check()) {
    stage_error("FAIL EXPORT ROOT", E_ROOT);
    return false;
  }
  uint32_t root_finished = platform_ticks();
  if (!timezone_load_native(network.settings.ftp.timezone,
                            &network.settings.ftp.zone)) {
    stage_error("FAIL TIMEZONE", E_CONFIG);
    return false;
  }
  clock_native_timezone(network.settings.ftp.zone);
  clock_native_configure(network.settings.ftp.timezone_offset_minutes);
  config_read_ok = true;
  log_native_configure(network.settings.log_display_level,
                       network.settings.log_file_level,
                       network.settings.log_file,
                       network.settings.log_scrollback_bytes,
                       network.settings.log_file_max_bytes,
                       network.settings.log_keep_files);
  uint32_t logging_finished = platform_ticks();
  if (dirty_on_mount) {
    event_log(&runtime_log,
              LOG_WARN,
              "storage",
              "SD card marked dirty. Check it for errors on a computer.");
  }
  initialize_preferences();
  if (configuration_defaulted) {
    event_log(
        &runtime_log, LOG_INFO, "config", "No settings file; using defaults");
  }
  log_export_root(network.settings.ftp.root);
  // Report after configuration so early boot measurements respect both sinks'
  // final filters. These independent timer reads include synchronous SD waits.
  uint32_t ticks_per_ms = platform_ticks_per_ms();
  event_log(&runtime_log,
            LOG_DEBUG,
            "boot",
            "Startup ms: display_ipc=%lu mount=%lu space=%lu config=%lu "
            "root=%lu logging=%lu",
            (unsigned long)((mount_started - boot_ticks) / ticks_per_ms),
            (unsigned long)((mount_finished - mount_started) / ticks_per_ms),
            (unsigned long)((space_finished - mount_finished) / ticks_per_ms),
            (unsigned long)((config_finished - space_finished) / ticks_per_ms),
            (unsigned long)((root_finished - config_finished) / ticks_per_ms),
            (unsigned long)((logging_finished - root_finished) / ticks_per_ms));
  return true;
}

static void firmware_progress(const char *name) {
  stage(name, 0);
}

static void run_application(void) {
  if (!storage_before()) {
    return;
  }
  stage("FTP CONFIG / ROOT", 0);
  if (!ftp_native_load(&network.settings.ftp, pump)) {
    stage_error("FAIL FTP CONFIG / ROOT", 1);
    return;
  }
  bool ready = prepare_network_credentials();
  firmftp_config_clear_key(&network.settings);
  wifi_secret_clear(&network.settings.ftp, sizeof(network.settings.ftp));
  if (ready) {
    log_native_flush(false);
    if (emergency_shutdown || check_sd_removed()) {
      wifi_secret_clear(&network.material, sizeof(network.material));
      return;
    }
    event_log(&runtime_log, LOG_INFO, "network", "Starting Wi-Fi");
    stage("FW SOURCE", 0);
    firmware_io = radio_load_native(&firmware,
                                    network.settings.nand_keys_path,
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
    RecoveryAction launch_kind = RECOVERY_STOP;
    uint32_t wait_ms = 0;
    while (!firmware_io && !check_sd_removed()) {
      app_lifecycle_begin(&lifecycle,
                          elapsed_ticks / platform_ticks_per_ms(),
                          launch_kind,
                          wait_ms);
      radio_state.bootstrap_attempted = radio_state.connection_attempted =
          false;
      radio_state.pending_restart = (RecoveryStep){0};
      uint64_t previous = lifecycle.count;
      memset(&transport.result, 0, sizeof(transport.result));
      memset(&connection.result, 0, sizeof(connection.result));
      log_native_resume();
      (void)sdio_session_native(
          &sdio_result, pump, radio_stage, radio_continue, NULL);
      log_native_pause();
      if (previous == lifecycle.count) {
        (void)record_attempt();
      }
      app_lifecycle_quiesced(
          &lifecycle, sdio_result.error, sdio_result.quiesced);
      if (pump() || sdio_result.error != SDIO_OK || !sdio_result.quiesced ||
          radio_state.pending_restart.action != RECOVERY_RESTART) {
        break;
      }
      // Timeout fallback only: SDIO has now safely reset its own radio.
      if (!retry_wait(radio_state.pending_restart, &wait_ms) ||
          !reload_settings()) {
        break;
      }
      launch_kind = RECOVERY_RESTART;
    }
  }
  wifi_secret_clear(&network.material, sizeof(network.material));
  app_network_forget_saved(&network);
  wifi_auth_clear(&authentication);
  if (emergency_shutdown || check_sd_removed()) {
    return;
  }
  // Probe always quiesces its own controller before ARM9 storage is touched.
  stage("SD ROOT STATUS", 0);
  Result res = 0;
  storage_ready = ftp_native_sd_check();
  if (!storage_ready) {
    stage_error("FAIL SD ROOT STATUS", res ? res : E_ROOT);
  } else if (radio_state.recovery_error) {
    stage_error("FAIL RECONNECT INPUT", radio_state.recovery_error);
  } else if (network.saved_error) {
    stage_error("FAIL SYSTEM NETWORKS", network.saved_error);
  } else if (network.credentials.error) {
    stage_error("FAIL AUTH INPUT",
                network.credentials.filesystem_error
                    ? network.credentials.filesystem_error
                    : network.credentials.error);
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
  } else if (transport.result.error) {
    stage_level(
        transport.result.error == RADIO_CANCELLED ? "SERVICE STOPPED"
                                                  : "RADIO SAFE STOP",
        transport.result.error,
        transport.result.error == RADIO_CANCELLED ? LOG_DEBUG : LOG_ERROR);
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

// Gather borrowed counters on the application owner. Formatting neither pumps
// the network nor starts filesystem work; all owners remain stable for the
// call.
static void log_diagnostics(const char *reason, bool force) {
  AppDiagnostics snapshot = {
      .build_id = FIRMFTP_BUILD_ID,
      .model = model_name(),
      .network_mode = ftp_native_memory() ? "TCP_MEMORY" : "FTP",
      .sdio = &sdio_result,
      .transport = &transport,
      .firmware = &firmware,
      .connection = &connection.result,
      .credential = &network.credentials,
      .auth = &authentication.result,
      .ip = net_ip_result(),
      .ftp = ftp_server_result(),
      .tcp = tcp_diag_result(),
      .completed = lifecycle.completed,
      .attempt_count = lifecycle.count,
      .attempt_kept = lifecycle.kept,
      .rescans = lifecycle.recovery.retries,
      .restarts = lifecycle.recovery.restarts,
      .recovery_error = radio_state.recovery_error,
      .firmware_io = firmware_io,
      .input_count = input_count,
      .ticks_per_ms = platform_ticks_per_ms(),
      .failed_blob = failed_blob,
      .config_read_ok = config_read_ok,
      .storage_ready = storage_ready,
      .bootstrap_attempted = radio_state.bootstrap_attempted,
      .connection_attempted = radio_state.connection_attempted,
      .ssid_configured = network.wifi.ssid_length != 0,
      .plaintext_credentials = network.wifi.plaintext_credentials,
      .writes_configured = ftp_native_config()->writes,
      .writes_unlocked = ftp_native_config()->unlocked,
      .auth_state = authentication.state,
      .auth_completed = authentication.completed,
      .auth_dropped = authentication.dropped,
      .auth_queued_keys = authentication.queued_keys,
      .auth_queued_tx = authentication.queued_tx,
      .auth_heap_used = ff_wpa_heap_used(),
      .auth_heap_high = ff_wpa_heap_high(),
  };
  for (unsigned i = 0; i < lifecycle.kept; ++i) {
    snapshot.recent_attempts[i] = app_lifecycle_recent(&lifecycle, i);
  }
  app_diagnostics_log(&runtime_log, &snapshot, reason, force);
}

static void log_ftp_events(void) {
  static uint64_t dropped;
  // Bounded dequeue in application context, never from raw TCP callbacks.
  // Queue overflow is visible; diagnostic logging cannot grow the queue.
  FtpEvent e;
  for (unsigned i = 0; i < 8 && ftp_event_pop(&e); ++i) {
    transfer_monitor_event(&transfer_monitor, &e);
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

// Called only after the session owner has drained FTP. A forced cutoff can
// interrupt even a normal shutdown, so check again after each pumping wait.
static void finish_storage(void) {
  (void)check_sd_removed();
  log_native_pause();
  if (check_sd_removed()) {
    // FTP has drained and the logger has collected its last reply. Neither
    // a file close nor a clean-volume marker is safe on replacement media.
    app_update_poll(ui_milliseconds(), false, true, 0);
    screenshot_controls(false, false, ui_milliseconds());
    mounted = false;
    return;
  }
  if (!emergency_shutdown) {
    for (unsigned i = 0; i < FTP_EVENT_CAPACITY / 8; ++i) {
      log_ftp_events();
    }
    log_diagnostics("exit", false);
    event_log(&runtime_log, LOG_INFO, "shutdown", "Shutting down");
  }
  log_native_flush(true);
  if (!mounted || check_sd_removed()) {
    mounted = false;
    return;
  }
  platform_stage = "UNMOUNT";
  // ARM9's terminal cleanup retries all remaining handles (FatFs close
  // syncs dirty files) before unmounting. Never race an outstanding job.
  Result res = emergency_shutdown ? PXI_sendCmd(IPC_CMD9_PREPARE_POWER, NULL, 0)
                                  : fUnmount(FS_DRIVE_SDMC);
  if (!check_sd_removed() && res) {
    platform_fault("SD_UNMOUNT");
  }
  mounted = false;
}

// Called only after the network owner has closed sockets, reset the radio
// and released all borrowed buffers. Do not re-enter the normal UI pump.
static void wait_for_eject_poweroff(void) {
  platform_stage = "SD REMOVED";
  event_log(&runtime_log, LOG_ERROR, "storage", "SD card ejected unsafely");
  log_native_input(0, KEY_DRIGHT);
  ui_system_status.wifi = APP_UI_WIFI_OFFLINE;
  ui_system_status.storage_total_valid = false;
  ui_system_status.storage_used_valid = false;
  app_ui_system_present(&ui_system_status);
  app_ui_sd_removed();
  display_power.wait_release = true;
  for (;;) {
    uint32_t now = platform_ticks();
    elapsed_ticks += (uint32_t)(now - last_ticks);
    last_ticks = now;
    uint32_t ms = ui_milliseconds();
    uint32_t buttons = button_events();
    if (buttons & MCU_IRQ_POWER_HELD) {
      return;
    }
    uint32_t keys = REG_HID_PAD & 0xfffu;
    TouchSample touch = touch_native_poll(ms);
    bool interactive = display_power_poll(
        &display_power,
        ms,
        keys || touch.pressed || buttons,
        0,
        preferences_initialized
            ? brightness_luminance(ui_settings.values.brightness,
                                   ui_settings.brightness)
            : 64,
        ui_settings.brightness.minimum);
    app_ui_touch(interactive && touch.pressed, touch.x, touch.y);
    app_ui_poll(0, interactive ? keys & ~previous_keys & KEY_A : 0, ms);
    previous_keys = keys;
    if (app_ui_action() == APP_UI_SHUTDOWN ||
        (interactive && (buttons & MCU_IRQ_POWER_PRESS))) {
      return;
    }
    platform_delay_ms(5);
  }
}

// Terminal boundary: callers have either drained storage or never started it.
static __attribute__((noreturn)) void power_off(void) {
  cleanDCache();
  new3ds_outer_sync();
  if (!I2C_writeRegIntSafe(I2C_DEV_CTR_MCU, MCU_REG_SYS_PWR, BIT(0))) {
    platform_fault("MCU_POWER_OFF");
  }
  platform_delay_ms(2000);
  platform_fault("POWER_OFF_TIMEOUT");
}

static __attribute__((noreturn)) void display_startup_failed(void) {
  // No SD mount, radio session or filesystem IPC has started. Avoid the normal
  // pump: a partially constructed UI must not receive callbacks or touch input.
  platform_stage = "UI INIT FAILED";
  consoleInit(GFX_LCD_BOT, NULL);
  ee_printf(
      "firmftp\n\nUI initialization failed.\nService was not started.\n\n"
      "Build: %s\n\nPress START to power off.\n",
      FIRMFTP_BUILD_ID);
  GFX_flushBuffers();
  // Require a fresh press so a held launch button cannot dismiss the error.
  while (REG_HID_PAD & KEY_START) {
    platform_delay_ms(5);
  }
  while (!(REG_HID_PAD & KEY_START)) {
    platform_delay_ms(5);
  }
  power_off();
}

int main(void) {
  platform_stage = "DISPLAY INIT";
  GFX_init(GFX_BGR565, GFX_BGR565, GFX_TOP_2D);
  // LVGL flushes partial rectangles directly into the displayed framebuffer;
  // there is no buffer-swap step. Do not rely on consoleInit's side effect.
  GFX_setDoubleBuffering(GFX_LCD_TOP, false);
  GFX_setDoubleBuffering(GFX_LCD_BOT, false);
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
  if (!ui_status_native_enable_battery_alarm()) {
    event_log(&runtime_log,
              LOG_WARN,
              "power",
              "Low-battery alarm unavailable; battery protection is limited");
  }
  // Discard stale UI presses, but a latched cutoff still applies at launch.
  if (button_events() & MCU_IRQ_POWER_HELD) {
    power_off();  // SD has not been mounted.
  }
  if (!app_ui_init(ui_flush, ui_milliseconds) ||
      !app_ui_log_init(ui_log_flush, consoleGetDefault()->font.gfx)) {
    display_startup_failed();
  }
  log_native_display(app_ui_log_present, APP_UI_LOG_ROWS);
  stage("DISPLAY OK", 0);
  run_application();
  wifi_secret_clear(io_buffer, sizeof(io_buffer));
  wifi_secret_clear(&network.settings, sizeof(network.settings));
  app_network_forget_saved(&network);
  ftp_native_clear_credentials();
  if (!check_sd_removed() && !exit_requested) {
    log_native_flush(false);
    log_native_resume();
    while (!exit_requested) {
      (void)pump();
      platform_delay_ms(5);
    }
  }
  finish_storage();
  if (sd_removed && !emergency_shutdown) {
    wait_for_eject_poweroff();
  }
  platform_stage = "POWER OFF";
  // All sessions, hash operations and diagnostics have finished. Release the
  // CPU-owned generator and volatile key store only at this terminal boundary.
  mbedtls_psa_crypto_free();
  power_off();
}
