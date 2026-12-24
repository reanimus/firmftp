/* SPDX-License-Identifier: GPL-3.0-only */
// Exercise the native application's actual static handoffs. Only hardware,
// storage and the live FTP result boundary are replaced; no parallel lifecycle.
#include <assert.h>
#include <stdlib.h>
#include <setjmp.h>
#include <stdarg.h>
#include "arm11/drivers/hid.h"
#include "ipc_handler.h"
#undef REG_HID_PAD
static unsigned test_keys;
#define REG_HID_PAD test_keys
// Rename application-boundary fakes in this translation unit only. The real
// adapter is linked for the radio path; dead stripping is not symbol isolation.
#define ftp_server_result test_ftp_server_result
#define ftp_server_client_view test_ftp_server_client_view
#define ftp_server_credentials_changed test_ftp_server_credentials_changed
#define ftp_server_stop test_server_stop
#define ftp_server_drained test_server_drained
#define ftp_server_restart test_server_restart
#define net_ip_result test_app_net_ip_result
#define main firmftp_native_main
#include "../../source/arm11/main.c"
#undef main
#undef ftp_server_result
#undef ftp_server_client_view
#undef ftp_server_credentials_changed

#undef ftp_server_stop
#undef ftp_server_drained
#undef ftp_server_restart
#undef net_ip_result
const NetIpResult *net_ip_result(void);

static bool initialize_network_authentication(void) {
  const AppRadio app = radio_context();
  return app_radio_authenticate(&app);
}
static bool prepare_selected_credentials(const SavedNetwork *selected) {
  const AppNetworkHooks hooks = network_hooks();
  return app_network_select(&network, selected, &hooks);
}
static const RadioScanPlan *network_scan_plan(void) {
  return app_network_scan_plan(&network);
}

EventLog runtime_log;
const char *platform_stage;
static FtpResult test_ftp;
static bool settings_accept, settings_completion;
static SettingsLogin keyboard_edit, submitted_login;
static unsigned credential_updates, settings_submissions;
static uint32_t settings_error;
static unsigned brightness_applied;
static uint32_t shell_events, ui_held, ui_down;
static bool lid_closed, ui_pressed, dark;
static unsigned cancelled_gestures;
static TouchSample test_touch;

u32 MCU_getIrqs(u32 mask) {
  assert(mask == (MCU_IRQ_SHELL_CLOSE | MCU_IRQ_SHELL_OPEN) ||
         mask == (MCU_IRQ_HOME_PRESS | MCU_IRQ_HOME_RELEASE |
                  MCU_IRQ_POWER_PRESS | MCU_IRQ_POWER_HELD));
  uint32_t events = shell_events & mask;
  shell_events &= ~mask;
  return events;
}
bool MCU_readRegArray(McuReg reg, void *out, u32 bytes) {
  assert(reg == MCU_REG_EX_HW_STAT && bytes == 1);
  *(uint8_t *)out = lid_closed ? 0 : 2;
  return true;
}
void GFX_powerOffBacklight(GfxBl mask) {
  assert(mask == GFX_BL_BOTH && !dark);
  dark = true;
}
void GFX_powerOnBacklight(GfxBl mask) {
  assert(mask == GFX_BL_BOTH && dark);
  dark = false;
}
static SettingsValues submitted_settings, edited_settings;
static bool edited_settings_ready;
static FtpConfig native_config;
static bool storage_safe = true, logger_busy;
static bool status_refresh_storage;
static AppUiSystemStatus presented_system_status;
// Battery telemetry supplied to the application by the native sampler.
static AppUiSystemStatus test_system_status;
static bool test_battery_alarm, test_battery_locked;
static FtpIo test_storage;
static unsigned unlocks, locks, opens, root_loads, saved_loads;
static AppUiAction test_ui_action;
static unsigned test_time_source;
static unsigned test_log_theme, test_log_theme_calls;
static unsigned interruption_prompts;
static unsigned power_prompts;
static bool power_prompt_transferring;
static unsigned emergency_starts, final_flushes, power_cleanups, unmounts;
static bool eject_signal;
static unsigned eject_notifications, eject_waits, logger_abandons;
bool sd_eject_received(void) {
  return eject_signal;
}
void log_native_sd_removed(void) {
  ++logger_abandons;
}
void app_ui_sd_removed(void) {
  ++eject_notifications;
  test_ui_action = APP_UI_NONE;
}
static unsigned logger_pauses, credential_loads;
static uint32_t saved_load_error;
static uint32_t test_clock;
static Result open_error, read_error, close_error;
static const char *configuration =
    "schema=firmftp-v1\nexport_root=sd:/ftp/\nssid=Test\n"
    "wifi_passphrase=TestPassword\nmode=ftp\nusername=user\npassword=test\n"
    "port=2121\npassive_first=50010\npassive_last=50073\nmax_sessions=4\nallow_"
    "writes=1\n";
static SavedNetworks system_profiles;

static bool server_drained = true, override_network;
static unsigned server_stops, server_starts, restart_failures;
static NetIpResult settings_network;
const NetIpResult *test_app_net_ip_result(void) {
  return override_network ? &settings_network : net_ip_result();
}
void test_server_stop(void) {
  ++server_stops;
  test_ftp.running = false;
}
bool test_server_drained(void) {
  return server_drained;
}
bool test_server_restart(uint32_t now,
                         const FtpConfig *config,
                         const FtpIo *storage) {
  (void)now;
  (void)config;
  (void)storage;
  ++server_starts;
  if (restart_failures) {
    --restart_failures;
    return false;
  }
  test_ftp.running = true;
  return true;
}
void ftp_native_set_server_settings(const SettingsValues *values) {
  native_config.port = values->port;
  native_config.first = values->passive_first;
  native_config.last = values->passive_last;
  native_config.sessions = values->max_sessions;
  strcpy(native_config.mdns_hostname, values->mdns_hostname);
}

const FtpResult *test_ftp_server_result(void) {
  return &test_ftp;
}
uint32_t platform_ticks(void) {
  return ++test_clock;
}
uint32_t platform_ticks_per_ms(void) {
  return 1;
}
McuSysModel MCU_getSystemModel(void) {
  return 0;
}
static jmp_buf startup_poweroff;
static bool testing_startup_failure, cache_cleaned, outer_synced;
static bool new_model;
static bool boost_enabled;
static unsigned mode_changes;
bool new3ds_active(void) {
  return new_model;
}
bool new3ds_l2_available(void) {
  return new_model;
}
bool new3ds_high_clock(void) {
  return boost_enabled;
}
bool new3ds_l2_enabled(void) {
  return boost_enabled;
}
bool new3ds_apply_boost(bool enabled) {
  assert(new_model && !settings_completion);
  ++mode_changes;
  boost_enabled = enabled;
  return true;
}
void new3ds_outer_sync(void) {
  assert(testing_startup_failure && cache_cleaned);
  outer_synced = true;
}
static unsigned startup_waits;
static char startup_message[512];
u32 ee_printf(const char *fmt, ...) {
  assert(testing_startup_failure);
  va_list arguments;
  va_start(arguments, fmt);
  int written =
      vsnprintf(startup_message, sizeof(startup_message), fmt, arguments);
  va_end(arguments);
  return written > 0 ? (u32)written : 0;
}
PrintConsole *consoleInit(GfxLcd lcd, PrintConsole *console) {
  assert(testing_startup_failure && lcd == GFX_LCD_BOT && !console);
  return NULL;
}
void GFX_flushBuffers(void) {
  assert(testing_startup_failure);
}
void cleanDCache(void) {
  assert(testing_startup_failure);
  cache_cleaned = true;
}
void platform_delay_ms(uint32_t ms) {
  if (eject_notifications) {
    assert(ms == 5 && !dark && !ui_pressed && ++eject_waits <= 3);
    // The A press carried in from normal operation must be consumed.
    test_keys = eject_waits == 1 ? 0 : eject_waits == 2 ? KEY_B : KEY_A;
    return;
  }
  assert(testing_startup_failure && ms == 5);
  ++startup_waits;
  // Initial held START must first be released, then pressed again.
  test_keys = startup_waits == 1   ? KEY_START
              : startup_waits == 2 ? 0
                                   : KEY_START;
}
bool I2C_writeRegIntSafe(I2cDevice device, u8 address, u8 value) {
  assert(testing_startup_failure && outer_synced && startup_waits == 3);
  assert(device == I2C_DEV_CTR_MCU && address == MCU_REG_SYS_PWR &&
         value == BIT(0));
  longjmp(startup_poweroff, 1);
}
void platform_fault(const char *reason) {
  fprintf(stderr, "Unexpected platform fault: %s\n", reason);
  abort();
}
static void startup_failure(void) {
  testing_startup_failure = true;
  cache_cleaned = outer_synced = false;
  startup_waits = 0;
  test_keys = KEY_START;
  unsigned previous_opens = opens;
  unsigned previous_inputs = input_count;
  if (!setjmp(startup_poweroff)) {
    display_startup_failed();
  }
  assert(strstr(startup_message, "UI initialization failed"));
  assert(strstr(startup_message, "Service was not started"));
  assert(strstr(startup_message, FIRMFTP_BUILD_ID));
  assert(opens == previous_opens && input_count == previous_inputs);
  testing_startup_failure = false;
  test_keys = 0;
}
bool clock_native_set_utc(int64_t seconds, uint32_t now) {
  (void)seconds;
  (void)now;
  return false;
}
void clock_native_poll(uint32_t now) {
  (void)now;
}
bool timezone_load_native(const char *name, const TimeZone **zone) {
  *zone = NULL;
  return timezone_name_valid(name);
}
bool clock_native_utc(int64_t *utc) {
  (void)utc;
  return false;
}
void clock_native_timezone(const TimeZone *zone) {
  (void)zone;
}
void clock_native_configure(int offset) {
  (void)offset;
}
static unsigned applied_keep;
bool log_native_prepare(size_t bytes, bool enabled) {
  (void)bytes;
  (void)enabled;
  return true;
}
void log_native_cancel(void) {
}
void log_native_apply(size_t bytes, bool enabled, size_t limit, unsigned keep) {
  (void)bytes;
  (void)enabled;
  (void)limit;
  applied_keep = keep;
}
void clock_native_apply_timezone(const TimeZone *zone, int minutes) {
  (void)zone;
  (void)minutes;
}
void log_native_input(uint32_t held, uint32_t down) {
  (void)held;
  (void)down;
}
void log_native_poll(void) {
}
static const char *emergency_cause;
void log_native_emergency(const char *reason) {
  emergency_cause = reason;
  ++emergency_starts;
}
bool log_native_storage_busy(void) {
  return logger_busy;
}
void log_native_pause(void) {
  ++logger_pauses;
}
void log_native_resume(void) {
}
void log_native_flush(bool finish) {
  if (finish && mounted) {
    assert(logger_pauses);
    ++final_flushes;
  }
}
u32 PXI_sendCmd(u32 command, const u32 *args, u32 words) {
  assert(command == IPC_CMD9_PREPARE_POWER && !args && !words);
  assert(emergency_shutdown && mounted &&
         final_flushes == power_cleanups + unmounts + 1);
  ++power_cleanups;
  return RES_OK;
}
Result fUnmount(FsDrive drive) {
  assert(drive == FS_DRIVE_SDMC && mounted && !emergency_shutdown);
  assert(final_flushes == power_cleanups + unmounts + 1);
  ++unmounts;
  return RES_OK;
}
bool ftp_native_storage_safe(void) {
  return storage_safe;
}
const FtpConfig *ftp_native_config(void) {
  return &native_config;
}
const FtpIo *ftp_native_storage(unsigned i) {
  assert(i == 0);
  return &test_storage;
}
bool ftp_native_memory(void) {
  return false;
}
bool ftp_upload_native_unlock(void) {
  ++unlocks;
  native_config.unlocked = true;
  return true;
}
void ftp_native_lock_writes(void) {
  ++locks;
  native_config.unlocked = false;
}
void ftp_native_battery_lock(bool locked) {
  test_battery_locked = locked;
  native_config.unlocked = native_config.always_writable && !locked;
}
bool ftp_native_battery_locked(void) {
  return test_battery_locked;
}
bool ui_status_native_enable_battery_alarm(void) {
  return true;
}
bool ui_status_native_take_battery_alarm(void) {
  bool alarm = test_battery_alarm;
  test_battery_alarm = false;
  return alarm;
}
bool ftp_native_load(const FtpConfig *config, bool (*cancel)(void)) {
  ++root_loads;
  if (!storage_safe || (cancel && cancel())) {
    return false;
  }
  native_config = *config;
  return true;
}
Result fOpen(FHandle *out, const char *path, u8 mode) {
  (void)path;
  (void)mode;
  ++opens;
  *out = 1;
  return open_error;
}
u32 fSize(FHandle h) {
  assert(h == 1);
  return strlen(configuration);
}
Result fRead(FHandle h, void *buffer, u32 size, u32 *count) {
  assert(h == 1 && size == strlen(configuration));
  memcpy(buffer, configuration, size);
  *count = size;
  return read_error;
}
Result fClose(FHandle h) {
  assert(h == 1);
  return close_error;
}
uint32_t saved_networks_load_native(const char *path,
                                    SavedNetworks *out,
                                    bool (*cancel)(void)) {
  (void)path;
  ++saved_loads;
  memset(out, 0, sizeof(*out));
  if (saved_load_error) {
    return saved_load_error;
  }
  if (cancel && cancel()) {
    return 1;
  }
  *out = system_profiles;
  return 0;
}
static bool entropy_read(void *ctx, unsigned lane, uint32_t *out) {
  uint32_t *state = ctx;
  *state = *state * 1664525u + 1013904223u + lane;
  *out = *state;
  return true;
}
static uint32_t credential_ticks(void *ctx) {
  (void)ctx;
  return platform_ticks();
}
static bool credential_cancel(void *ctx) {
  (void)ctx;
  return pump();
}
WifiCredentialError wifi_load_credentials_native(const WifiConfig *config,
                                                 const uint8_t *psk,
                                                 size_t pn,
                                                 const uint8_t *pmk,
                                                 const uint8_t *wep_key,
                                                 WifiAuthMaterial *out,
                                                 WifiCredentialResult *result,
                                                 bool (*cancel)(void)) {
  assert(cancel == pump);
  ++credential_loads;
  uint32_t seed = 42;
  WifiCredentialIo nonce = {.ticks = credential_ticks,
                            .cancel = credential_cancel,
                            .ticks_per_ms = 1};
  WifiEntropyIo entropy = {
      &seed, entropy_read, credential_ticks, credential_cancel, 1};
  return wifi_inline_credentials(
      config, psk, pn, pmk, wep_key, &nonce, &entropy, out, result);
}
static bool all_zero(const void *data, size_t size) {
  const uint8_t *bytes = data;
  for (size_t i = 0; i < size; ++i) {
    if (bytes[i]) {
      return false;
    }
  }
  return true;
}
static void reset_input(void) {
  test_keys = previous_keys = last_down = 0;
  exit_requested = shutdown_notice = emergency_shutdown = false;
  unlocks = locks = 0;
  native_config.unlocked = false;
  test_ui_action = APP_UI_NONE;
  memset(&diagnostic_trigger, 0, sizeof(diagnostic_trigger));
  memset(&test_ftp, 0, sizeof(test_ftp));
}
static void input_priority(void) {
  const unsigned stopping[] = {
      KEY_START, KEY_START | KEY_B, KEY_START | KEY_L | KEY_R};
  for (unsigned i = 0; i < sizeof(stopping) / sizeof(stopping[0]); ++i) {
    reset_input();
    test_ftp.running = true;
    test_keys = stopping[i] | KEY_X;
    test_ui_action = APP_UI_SHUTDOWN;
    assert(pump());
    assert(!unlocks);
    if (stopping[i] & KEY_START) {
      assert(!diagnostic_trigger.emitted);
    }
    test_keys = 0;
    assert(pump());  // Shutdown remains latched after release.
    test_keys = KEY_X;
    test_ui_action = APP_UI_UNLOCK;
    assert(pump() && !unlocks);
  }
  reset_input();
  test_ftp.running = true;
  test_keys = KEY_B | KEY_L | KEY_R;
  assert(!pump() && !exit_requested && !diagnostic_trigger.emitted);
  test_keys = KEY_X;
  assert(!pump() && !unlocks);  // X has no write-unlock action.
  assert(!pump() && !unlocks);  // Nor does holding it.
  test_keys = 0;
  test_ui_action = APP_UI_UNLOCK;
  assert(!pump() && unlocks == 1);
  assert(!pump() && unlocks == 1);  // UI actions are consumed once.
  test_ui_action = APP_UI_LOCK;
  assert(!pump() && locks == 1 && !native_config.unlocked);
  assert(!pump() && locks == 1);
  test_ui_action = APP_UI_UNLOCK;
  assert(!pump() && unlocks == 2 && native_config.unlocked);
  reset_input();
  test_ui_action = APP_UI_UNLOCK;
  assert(!pump() && !unlocks);  // Not serving: refuse even a queued UI action.
  reset_input();
}
static void configuration_fallback(void) {
  uint32_t size = 0;
  for (unsigned i = 0; i < 2; ++i) {
    open_error = i ? RES_FR_NO_PATH : RES_FR_NO_FILE;
    assert(read_configuration_file(FF_CONFIG_MAX, &size) == RES_OK);
    FirmftpConfig settings;
    assert(configuration_defaulted &&
           firmftp_config(io_buffer, size, &settings));
    assert(!strcmp(settings.ftp.user, "root") && !settings.wifi.ssid_length);
  }
  open_error = RES_FR_DISK_ERR;
  assert(read_configuration_file(FF_CONFIG_MAX, &size) == RES_FR_DISK_ERR);
  assert(!configuration_defaulted);
  open_error = RES_OK;
  assert(read_configuration_file(FF_CONFIG_MAX, &size) == RES_OK);
  assert(!configuration_defaulted && size == strlen(configuration));
  assert(!memcmp(io_buffer, configuration, size));
  wifi_secret_clear(io_buffer, sizeof(io_buffer));
}

static void reload_ownership(void) {
  opens = root_loads = 0;
  storage_safe = false;
  memset(&network.settings, 0xa5, sizeof(network.settings));
  FirmftpConfig before = network.settings;
  assert(!reload_settings());
  assert(!opens && !root_loads &&
         !memcmp(&network.settings, &before, sizeof(network.settings)));
  storage_safe = true;
  logger_busy = true;
  assert(!reload_settings() && !opens && !root_loads);
  assert(!memcmp(&network.settings, &before, sizeof(network.settings)));
  logger_busy = false;
  memset(&network.settings, 0, sizeof(network.settings));
  assert(reload_settings());
  assert(opens == 1 && root_loads == 1);
  assert(all_zero(io_buffer, sizeof(io_buffer)));
  assert(all_zero(network.settings.passphrase,
                  sizeof(network.settings.passphrase)));
  assert(all_zero(&network.settings.ftp, sizeof(network.settings.ftp)));
  assert(!all_zero(network.material.pmk, sizeof(network.material.pmk)));
  wifi_secret_clear(&network.material, sizeof(network.material));
  // Failed reads/closes cannot reach a replacement storage owner.
  for (unsigned error = 0; error < 2; ++error) {
    read_error = error == 0 ? 1 : 0;
    close_error = error == 1 ? 1 : 0;
    unsigned loads = root_loads;
    assert(!reload_settings() && root_loads == loads);
    assert(all_zero(io_buffer, sizeof(io_buffer)));
  }
  read_error = close_error = 0;
  exit_requested = true;
  unsigned before_exit = opens;
  assert(!reload_settings() && opens == before_exit);
  reset_input();
}
static void history_accounting(void) {
  memset(&lifecycle, 0, sizeof(lifecycle));
  memset(&test_ftp, 0, sizeof(test_ftp));
  test_ftp.stopped = true;
  test_ftp.uploads = 2;
  test_ftp.transfers = 3;
  test_ftp.written = 100;
  test_ftp.synced = 90;
  test_ftp.acked = 200;
  unsigned served = 0;
  for (unsigned i = 0; i < RECOVERY_RECORDS * 3 + 1; ++i) {
    app_lifecycle_begin(&lifecycle, i, RECOVERY_RESCAN, 1000);
    elapsed_ticks = i + 1;
    if (i % 3 == 0) {
      assert(app_lifecycle_online(&lifecycle, i));
      ++served;
    }
    assert(record_attempt());
    assert(lifecycle.count == i + 1);
    assert(lifecycle.kept ==
           (i + 1 < RECOVERY_RECORDS ? i + 1 : RECOVERY_RECORDS));
    for (unsigned j = 0; j < lifecycle.kept; ++j) {
      unsigned id = i + 1 - lifecycle.kept + j;
      const AppAttemptRecord *record = app_lifecycle_recent(&lifecycle, j);
      assert(record->started == id && record->ended == id + 1);
      assert(record->ftp.uploads == (id % 3 == 0 ? 2 : 0));
    }
    assert(lifecycle.completed.uploads == served * 2 &&
           lifecycle.completed.transfers == served * 3);
    assert(lifecycle.completed.written == served * 100 &&
           lifecycle.completed.synced == served * 90);
    assert(lifecycle.completed.acked == served * 200);
  }
}
static void saved_credential_handoff(void) {
  const WifiSecurity modes[] = {
      WIFI_SECURITY_WPA2_AES, WIFI_SECURITY_WEP, WIFI_SECURITY_OPEN};
  for (unsigned mode = 0; mode < sizeof(modes) / sizeof(modes[0]); ++mode) {
    reset_input();
    memset(&network.settings, 0, sizeof(network.settings));
    memset(&system_profiles, 0, sizeof(system_profiles));
    system_profiles.count = 1;
    SavedNetwork *profile = &system_profiles.networks[0];
    profile->wifi.security = modes[mode];
    profile->wifi.ssid_length = 3;
    memcpy(profile->wifi.ssid, "AP!", 3);
    profile->wifi.wep_key_size = 13;
    profile->wifi.wep_key_index = 0;
    memset(profile->pmk, 0xa5, sizeof(profile->pmk));
    memset(profile->wep_key, 0x5a, sizeof(profile->wep_key));
    profile->ip = (NetIpConfig){.manual = true,
                                .address = {192, 0, 2, 42},
                                .netmask = {255, 255, 255, 0}};
    network.saved_loaded = false;
    network.wifi = network.settings.wifi;
    unsigned loads = saved_loads;
    assert(prepare_network_credentials() && saved_loads == loads + 1);
    assert(all_zero(&network.material, sizeof(network.material)));
    const RadioScanPlan *plan = network_scan_plan();
    assert(plan->count == 1 &&
           plan->networks[0] == &network.saved.networks[0].wifi);
    // Native scan observer selects from the persistent owner, not stack data.
    wifi_prepare(&connection, &network.wifi);
    uint8_t beacon[64] = {4, 16, 0x6c, 9, 1};  // BSS, 2412 MHz.
    beacon[6] = 0xd6;
    beacon[7] = 0xff;  // -42 dBm.
    memcpy(beacon + 8, (uint8_t[]){2, 6, 7, 8, 9, 10}, 6);
    beacon[28] = modes[mode] == WIFI_SECURITY_OPEN ? 0 : 16;
    beacon[30] = 0;
    beacon[31] = 3;
    memcpy(beacon + 32, "AP!", 3);
    size_t bytes = 35 + wifi_security_ie(modes[mode], beacon + 35);
    saved_networks_observe(&network.saved, &connection, beacon, bytes);
    assert(network.saved.selected == 0 && connection.result.selected);
    SavedNetworks cache = network.saved;
    assert(prepare_selected_credentials(&network.saved.networks[0]));
    assert(!memcmp(&network.saved, &cache, sizeof(cache)));
    assert(!memcmp(
        &network.settings.ip, &profile->ip, sizeof(network.settings.ip)));
    assert(network.wifi.security == modes[mode]);
    // Mutation of the borrowed input cannot change the retained material.
    memset(network.saved.networks[0].pmk, 0, sizeof(profile->pmk));
    memset(network.saved.networks[0].wep_key, 0, sizeof(profile->wep_key));
    firmftp_config_clear_key(&network.settings);
    assert(initialize_network_authentication());
    assert(all_zero(&network.material, sizeof(network.material)) &&
           connection.ip_seed);
    assert(connection.auth == &authentication && connection.ip_enabled);
    assert(!memcmp(&connection.ip_config, &profile->ip, sizeof(profile->ip)));
    if (modes[mode] == WIFI_SECURITY_WEP) {
      const WifiAuthAction *action = wifi_auth_action(&authentication);
      assert(action && action->kind == WIFI_ACTION_KEY &&
             action->data[3] == 13);
      assert(!memcmp(action->data + 12, profile->wep_key, 13));
    } else if (modes[mode] == WIFI_SECURITY_WPA2_AES) {
      assert(!memcmp(
          authentication.secret.pmk, profile->pmk, sizeof(profile->pmk)));
    } else {
      assert(!wifi_auth_action(&authentication));
      assert(all_zero(authentication.secret.pmk,
                      sizeof(authentication.secret.pmk)));
    }
    wifi_auth_clear(&authentication);
    net_ip_stop();
    network.saved = cache;
    network.saved.failure_order[0] = 1;
    // A rescan keeps cached credentials/failure order and resets selection.
    assert(prepare_network_credentials() && saved_loads == loads + 1);
    assert(network.saved.selected == network.saved.count);
    assert(network.saved.failure_order[0] == 1);
    assert(all_zero(network.saved.scan, sizeof(network.saved.scan)));
    assert(!memcmp(
        network.saved.networks, cache.networks, sizeof(cache.networks)));
    // Cancellation during device entropy acquisition erases the copied key.
    test_ui_action = APP_UI_SHUTDOWN;
    assert(!prepare_selected_credentials(&network.saved.networks[0]));
    assert(all_zero(&network.material, sizeof(network.material)));
    reset_input();
    // Invalid material cannot leave an initialized owner or retained secrets.
    memset(&network.material, 0xa5, sizeof(network.material));
    memset(network.material.nonce, 0, sizeof(network.material.nonce));
    assert(!initialize_network_authentication());
    assert(!authentication.result.initialized &&
           all_zero(&network.material, sizeof(network.material)));
    // Replacing saved selection with explicit INI settings drops the cache.
    assert(reload_settings());
    assert(!network.saved_loaded &&
           all_zero(&network.saved, sizeof(network.saved)));
    plan = network_scan_plan();
    assert(plan->count == 1 && plan->networks[0] == &network.wifi);
    assert(saved_loads == loads + 1);
    wifi_secret_clear(&network.material, sizeof(network.material));
  }
}

static void network_configuration_lifetimes(void) {
  reset_input();
  memset(&network, 0, sizeof(network));
  // A failed system load cannot prepare credentials or mark a usable cache.
  memset(&network.material, 0xa5, sizeof(network.material));
  unsigned loads = saved_loads;
  unsigned pauses = logger_pauses;
  unsigned credentials = credential_loads;
  saved_load_error = 123;
  assert(!prepare_network_credentials());
  assert(saved_loads == loads + 1 && logger_pauses == pauses + 1);
  assert(credential_loads == credentials && !network.saved_loaded);
  assert(network.saved_error == saved_load_error);
  assert(network.credentials.error == WIFI_CREDENTIAL_IO &&
         network.credentials.filesystem_error == saved_load_error);
  assert(all_zero(&network.material, sizeof(network.material)));
  assert(all_zero(&network.saved, sizeof(network.saved)));
  assert(!strcmp(platform_stage, "FAIL SYSTEM NETWORKS"));

  // All six saved records fit the persistent scan plan. Loading the cache
  // does not obtain device entropy until the scan has selected a profile.
  saved_load_error = 0;
  memset(&system_profiles, 0, sizeof(system_profiles));
  system_profiles.count = SAVED_NETWORK_MAX;
  for (unsigned i = 0; i < SAVED_NETWORK_MAX; ++i) {
    system_profiles.networks[i].wifi.ssid_length = 1;
    system_profiles.networks[i].wifi.ssid[0] = 'A' + i;
  }
  assert(prepare_network_credentials());
  assert(network.saved_loaded && !network.saved_error);
  assert(credential_loads == credentials);
  const RadioScanPlan *plan = network_scan_plan();
  assert(plan == &network.scan_plan && plan->count == SAVED_NETWORK_MAX);
  for (unsigned i = 0; i < plan->count; ++i) {
    assert(plan->networks[i] == &network.saved.networks[i].wifi);
  }
  // Explicit WEP and raw-PMK inputs bypass NAND even if loading it would fail.
  // Per-attempt material owns the key before the INI secrets are discarded.
  saved_load_error = 123;
  const WifiSecurity modes[] = {WIFI_SECURITY_WEP, WIFI_SECURITY_WPA2_AES};
  loads = saved_loads;
  for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
    network.settings.wifi = (WifiConfig){.ssid_length = 1,
                                         .ssid = {'E'},
                                         .security = modes[i],
                                         .wep_key_size = 13};
    network.wifi = network.settings.wifi;
    network.settings.raw_pmk = modes[i] != WIFI_SECURITY_WEP;
    memset(network.settings.pmk, 0x5a, sizeof(network.settings.pmk));
    memset(network.settings.wep_key, 0x5a, sizeof(network.settings.wep_key));
    assert(prepare_network_credentials());
    assert(saved_loads == loads && !network.saved_loaded);
    assert(all_zero(&network.saved, sizeof(network.saved)));
    firmftp_config_clear_key(&network.settings);
    const uint8_t *key = modes[i] == WIFI_SECURITY_WEP
                             ? network.material.wep_key
                             : network.material.pmk;
    for (unsigned j = 0; j < (modes[i] == WIFI_SECURITY_WEP ? 13u : 32u); ++j) {
      assert(key[j] == 0x5a);
    }
  }
  // Terminal cache erasure does not erase the independent error evidence or
  // material owner; the native auth handoff/exit must still clear that owner.
  network.saved = system_profiles;
  network.saved_loaded = true;
  network.saved_error = 456;
  app_network_forget_saved(&network);
  assert(!network.saved_loaded &&
         all_zero(&network.saved, sizeof(network.saved)));
  assert(network.saved_error == 456 && network.material.pmk[0] == 0x5a);
  wifi_secret_clear(&network, sizeof(network));
  saved_load_error = 0;
}

// Exercise native counter capture and the production formatter together. The
// file FIFO is inspected without driving storage, so snapshots cannot hide
// protocol work or accidentally rely on file polling to complete.
static LogFile diagnostic_file;
static char diagnostic_scrollback[65536];
static char diagnostic_text[65536];
static unsigned diagnostic_drains;

static bool diagnostic_drain(void *context) {
  (void)context;
  ++diagnostic_drains;
  return false;
}

static void diagnostic_reset(LogLevel display, LogLevel file) {
  event_log_init(
      &runtime_log, 1234, diagnostic_scrollback, sizeof(diagnostic_scrollback));
  event_log_levels(&runtime_log, display, file);
  const LogIo io = {.drain = diagnostic_drain};
  log_file_init(&diagnostic_file, &runtime_log, &io, true, 0);
  diagnostic_drains = 0;
}

static const char *diagnostic_output(void) {
  assert(diagnostic_file.queued < sizeof(diagnostic_text));
  memcpy(diagnostic_text, diagnostic_file.queue, diagnostic_file.queued);
  diagnostic_text[diagnostic_file.queued] = '\0';
  assert(!runtime_log.diagnostics && !runtime_log.diagnostics_forced);
  assert(!diagnostic_drains);
  return diagnostic_text;
}

static void diagnostic_snapshots(void) {
  reset_input();
  memset(&transport, 0, sizeof(transport));
  memset(&connection, 0, sizeof(connection));
  memset(&firmware, 0, sizeof(firmware));
  memset(&authentication, 0, sizeof(authentication));
  memset(&network.credentials, 0, sizeof(network.credentials));
  memset(&sdio_result, 0, sizeof(sdio_result));
  // Evicted history must not trim boot totals. The live service must be added
  // once while running, but excluded after its counters have been accumulated.
  memset(&lifecycle, 0, sizeof(lifecycle));
  for (unsigned i = 0; i < RECOVERY_RECORDS + 4; ++i) {
    app_lifecycle_begin(&lifecycle, i, RECOVERY_STOP, 0);
    elapsed_ticks = i + 10;
    (void)record_attempt();
  }
  lifecycle.completed.uploads = 100;
  lifecycle.completed.transfers = 200;
  lifecycle.completed.written = 300;
  lifecycle.completed.synced = 400;
  lifecycle.completed.acked = 500;
  test_ftp = (FtpResult){.running = true,
                         .uploads = 2,
                         .transfers = 3,
                         .written = 4,
                         .synced = 5,
                         .acked = 6};
  // Diagnostic views expose predicates, never authentication buffers or SSIDs.
  strcpy((char *)authentication.secret.pmk, "private-pmk-sentinel");
  strcpy((char *)network.wifi.ssid, "private-ssid-sentinel");
  network.wifi.ssid_length = 21;
  sdio_result.vendor = 0x271;
  sdio_result.device = 0x201;
  sdio_result.identity_valid = true;
  native_config.writes = native_config.unlocked = true;

  diagnostic_reset(LOG_ERROR, LOG_ERROR);
  log_diagnostics("exit", false);
  assert(!diagnostic_file.queued && !runtime_log.next);
  diagnostic_output();

  diagnostic_reset(LOG_INFO, LOG_INFO);
  log_diagnostics("exit", false);
  const char *text = diagnostic_output();
  assert(strstr(text,
                "uploads 102, transfers 203; written 304 B, synced 405 B, "
                "download ACKed 506 B"));
  assert(!strstr(text, "[D]") && !strstr(text, "details:"));
  test_ftp.running = false;
  diagnostic_reset(LOG_INFO, LOG_INFO);
  log_diagnostics("exit", false);
  text = diagnostic_output();
  assert(strstr(text,
                "uploads 100, transfers 200; written 300 B, synced 400 B, "
                "download ACKed 500 B"));

  diagnostic_reset(LOG_ERROR, LOG_DEBUG);
  runtime_allocated(123);
  runtime_allocated(32);
  runtime_freed(32);
  runtime_render(7);
  runtime_storage(IPC_CMD9_FREAD, 4);
  runtime_storage(IPC_CMD9_FREAD, 8);
  runtime_loop(UINT32_MAX - 2);
  runtime_loop(4);
  assert(!diagnostic_file.queued);
  log_diagnostics("exit", false);
  text = diagnostic_output();
  assert(!runtime_log.next);  // File DEBUG must not promote display ERROR.
  assert(strstr(text, "BEGIN detailed diagnostics: exit"));
  assert(
      strstr(text, "Guarded heap live=123 B peak=155 B largest_request=123 B"));
  assert(strstr(text, "SD read samples=2 mean_us=6000 max_us=8000"));
  assert(strstr(text, "LVGL render samples=1 mean_us=7000 max_us=7000"));
  assert(strstr(text, "Main pump gap samples="));
  assert(strstr(text, "Network current/peak/limit"));
  assert(strstr(text, "vendor=0271 device=0201 identity_valid=1"));
  assert(strstr(text, "ftp_writes_configured=1 unlocked=1"));
  assert(!strstr(text, "private-pmk-sentinel"));
  assert(!strstr(text, "private-ssid-sentinel"));
  assert(strstr(text, "network=FTP"));
  assert(!strstr(text, "bad_pmk_test=") && !strstr(text, "absent_ap_test="));
  assert(!strstr(text, "nonce_reserved=") && !strstr(text, "nonce_slot="));
  const char *first = strstr(text, "attempt_timing=4 ");
  const char *last = strstr(text, "attempt_timing=19 ");
  assert(first && last && first < last);
  assert(!strstr(text, "attempt_timing=3 "));
  assert(strstr(text, "END detailed diagnostics: exit"));

  diagnostic_reset(LOG_ERROR, LOG_ERROR);
  log_diagnostics("Local controls", true);
  text = diagnostic_output();
  assert(runtime_log.next &&
         strstr(text, "END detailed diagnostics: Local controls"));
  uint64_t queued = diagnostic_file.queued;
  log_diagnostics("exit", false);
  assert(diagnostic_file.queued == queued);  // Forced levels did not persist.
  assert(event_log_diagnostics_begin(&runtime_log, false));
  log_diagnostics("nested", true);
  assert(diagnostic_file.queued == queued && runtime_log.diagnostics);
  event_log_diagnostics_end(&runtime_log);

  // Invalid borrowed firmware data terminates details with a warning, while
  // still ending the snapshot so the next explicit request can succeed.
  diagnostic_reset(LOG_DEBUG, LOG_DEBUG);
  transport.result.verified_blobs = 1;
  log_diagnostics("hash failure", false);
  text = diagnostic_output();
  assert(strstr(
      text, "[W] diagnostics: Some diagnostic fields could not be formatted"));
  assert(strstr(text, "END detailed diagnostics: hash failure"));
  assert(!strstr(text, "connection_attempted="));
  static const uint8_t blob[] = "abc";
  firmware.data[0] = blob;
  firmware.size[0] = sizeof(blob) - 1;
  diagnostic_reset(LOG_DEBUG, LOG_DEBUG);
  log_diagnostics("hash success", false);
  text = diagnostic_output();
  assert(strstr(
      text,
      "sha256="
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  assert(strstr(text, "END detailed diagnostics: hash success"));
  assert(!strstr(text, "[W]"));

  diagnostic_reset(LOG_ERROR, LOG_DEBUG);
  diagnostic_file.queued = LOG_QUEUE;
  log_diagnostics("queue full", false);
  assert(diagnostic_file.queued == LOG_QUEUE);
  assert(runtime_log.diagnostic_file_dropped && !runtime_log.diagnostics);
  assert(!diagnostic_drains);
}

static void saved_scan_diagnostics(void) {
  memset(&network, 0, sizeof(network));
  network.saved_loaded = true;
  network.saved.count = 2;
  network.saved.selected = 1;
  for (unsigned i = 0; i < 2; ++i) {
    SavedNetwork *profile = &network.saved.networks[i];
    profile->slot = (uint8_t)(i + 1);
    profile->wifi.security = WIFI_SECURITY_WPA2_AES;
    memcpy(profile->wifi.ssid, "PRIVATE-SSID", 12);
    memcpy(profile->pmk, "PRIVATE-KEY", 11);
  }
  network.saved.scan[1] =
      (SavedNetworkScan){.eligible_events = 3, .peak_rssi = -42};
  network.saved.failure_order[0] = 2;
  diagnostic_reset(LOG_INFO, LOG_INFO);
  app_network_log_scan(&network, &runtime_log, RADIO_OK);
  assert(!diagnostic_file.queued && !runtime_log.next);
  diagnostic_reset(LOG_INFO, LOG_DEBUG);
  app_network_log_scan(&network, &runtime_log, RADIO_OK);
  const char *text = diagnostic_output();
  assert(
      strstr(text, "Saved scan result=OK selected_slot=2 selected_record=0"));
  assert(strstr(text,
                "slot=1 record=0 security=WPA2/AES failure_rank=2 eligible=0 "
                "peak_rssi=0 selected=0"));
  assert(strstr(text,
                "slot=2 record=0 security=WPA2/AES failure_rank=0 eligible=3 "
                "peak_rssi=-42 selected=1"));
  assert(!strstr(text, "PRIVATE") && !runtime_log.next);
  network.saved.selected = network.saved.count;
  diagnostic_reset(LOG_DEBUG, LOG_DEBUG);
  app_network_log_scan(&network, &runtime_log, RADIO_AP_NOT_FOUND);
  assert(strstr(diagnostic_output(), "selected_slot=0 selected_record=0"));
  network.saved_loaded = false;
  diagnostic_reset(LOG_DEBUG, LOG_DEBUG);
  app_network_log_scan(&network, &runtime_log, RADIO_OK);
  assert(!diagnostic_file.queued);
}

static void ui_telemetry_ownership(void) {
  exit_requested = false;
  test_ftp.running = true;
  storage_safe = true;
  logger_busy = false;
  platform_stage = "FTP SERVING";
  static const WifiLink link = {0};
  connection.link = &link;
  connection.result.error = WIFI_OK;
  connection.result.associated = true;
  connection.result.signal_valid = true;
  connection.result.signal_dbm = -61;
  connection.result.signal_ms = 100;
  connection.clock_ms = 1000;
  ui_update();
  assert(status_refresh_storage);
  assert(presented_system_status.wifi == APP_UI_WIFI_CONNECTED);
  assert(presented_system_status.signal_valid &&
         presented_system_status.signal_dbm == -61);
  storage_safe = false;
  ui_update();
  assert(!status_refresh_storage);
  storage_safe = true;
  logger_busy = true;
  ui_update();
  assert(!status_refresh_storage);
  logger_busy = false;
  connection.clock_ms = 15101;
  ui_update();
  assert(!presented_system_status.signal_valid);
  connection.link = NULL;
  test_ftp.running = false;
  platform_stage = "SCAN";
  ui_update();
  assert(!status_refresh_storage &&
         presented_system_status.wifi == APP_UI_WIFI_SEARCHING);
  platform_stage = "FAIL CONFIG READ";
  ui_update();
  assert(presented_system_status.wifi == APP_UI_WIFI_OFFLINE);
}

static void ui_failure_messages(void) {
  exit_requested = false;
  connection.result.error = WIFI_OK;
  struct {
    const char *stage;
    const char *heading;
    const char *advice;
  } cases[] = {
      {"FAIL SD MOUNT", "SD card unavailable", "Power off"},
      {"FAIL CONFIG READ", "Settings unavailable", "3ds/firmftp/firmftp.ini"},
      {"FAIL CONFIG", "Check settings", "firmftp.ini"},
      {"FAIL TIMEZONE", "Time zone unavailable", "timezone"},
      {"FAIL EXPORT ROOT", "Folder unavailable", "SD card"},
      {"FAIL RECONNECT ROOT", "Folder unavailable", "SD card"},
      {"FAIL SYSTEM NETWORKS", "Wi-Fi settings unavailable", "System Settings"},
      {"FAIL AUTH INPUT", "Wi-Fi setup failed", "Server details"},
      {"FAIL FW LOAD", "Wi-Fi firmware unavailable", "firmware setup guide"},
      {"FAIL RECONNECT STORAGE", "Storage unavailable", "Power off"},
      {"RADIO SAFE STOP", "Wi-Fi stopped", "Server details"},
      {"NETWORK SAFE STOP", "Wi-Fi stopped", "Power off fully"},
  };
  network.credentials.error = WIFI_CREDENTIAL_ENTROPY;
  for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    platform_stage = cases[i].stage;
    // A stale running result must never override a terminal failure.
    test_ftp.running = true;
    ui_update();
    assert(!ui_snapshot.ready && !ui_snapshot.address[0]);
    assert(!strcmp(ui_snapshot.status, cases[i].heading));
    assert(strstr(ui_snapshot.guidance, cases[i].advice));
    assert(!strstr(ui_snapshot.guidance, "Retrying automatically"));
    // Server details gets the stage and build as separate values.
    assert(ui_snapshot.failed && !strcmp(ui_snapshot.stage, cases[i].stage));
    assert(!strcmp(ui_snapshot.build, FIRMFTP_BUILD_ID));
    assert(ui_snapshot.radio[0] && ui_snapshot.last_step[0]);
    assert(presented_system_status.wifi == APP_UI_WIFI_OFFLINE);
  }
  platform_stage = "FAIL CONFIG";
  config_issue = (ConfigIssue){.line = 17, .problem = "Unknown setting"};
  ui_update();
  assert(strstr(ui_snapshot.guidance, "line 17") &&
         strstr(ui_snapshot.guidance, "Unknown setting"));
  config_issue = (ConfigIssue){0};
  platform_stage = "FAIL AUTH INPUT";
  network.credentials.error = WIFI_CREDENTIAL_PASSPHRASE;
  network.settings.wifi.ssid_length = 0;
  ui_update();
  assert(strstr(ui_snapshot.guidance, "System Settings"));
  network.settings.wifi.ssid_length = 1;
  ui_update();
  assert(strstr(ui_snapshot.guidance, "firmftp.ini"));
  network.settings.wifi.ssid_length = 0;
  test_ftp.running = false;
  platform_stage = "SEEKING NETWORK";
  connection.result.error = WIFI_AUTH_TIMEOUT;
  ui_update();
  assert(!strcmp(ui_snapshot.status, "Wi-Fi connection failed"));
  assert(!ui_snapshot.failed);  // Still retrying, not stopped.
  assert(strstr(ui_snapshot.guidance, "Retrying automatically"));
  assert(!strstr(ui_snapshot.guidance, "password"));
  connection.result.error = WIFI_DHCP_TIMEOUT;
  ui_update();
  assert(!strcmp(ui_snapshot.status, "No network address"));
  connection.result.error = NET_IP_CONFLICT;
  ui_update();
  assert(!strcmp(ui_snapshot.status, "Address already in use"));
  connection.result.error = WIFI_OK;
  platform_stage = "DHCP WAIT";
  ui_update();
  assert(!strcmp(ui_snapshot.status, "Getting an address..."));
  platform_stage = "SCAN";
  ui_update();
  assert(!strcmp(ui_snapshot.status, "Searching for Wi-Fi..."));
  platform_stage = "SD SPACE";
  ui_update();
  assert(!strcmp(ui_snapshot.status, "Reading SD capacity..."));
  assert(strstr(ui_snapshot.guidance, "Reading card capacity"));
  platform_stage = "FAIL CONFIG READ";
  exit_requested = true;
  ui_update();
  assert(!strcmp(ui_snapshot.status, "Shutting down..."));
  exit_requested = false;
  test_ftp.running = true;
  platform_stage = "FTP SERVING";
  ui_update();
  assert(ui_snapshot.ready && !strcmp(ui_snapshot.status, "Ready to connect"));
  assert(!ui_snapshot.failed && !strcmp(ui_snapshot.stage, "FTP SERVING"));
  // Both time services are named for the chooser. Without an address none
  // can be used, and a choice outside the list starts nothing.
  assert(!strcmp(ui_snapshot.time_sources[0].name, "Cloudflare"));
  assert(!strcmp(ui_snapshot.time_sources[0].host, "time.cloudflare.com"));
  assert(!strcmp(ui_snapshot.time_sources[1].name, "NTP Pool"));
  assert(!strcmp(ui_snapshot.time_sources[1].host, "firmftp.pool.ntp.org"));
  assert(!ui_snapshot.time_sources[0].available &&
         !ui_snapshot.time_sources[1].available);
  assert(ui_snapshot.time_phase == APP_UI_TIME_IDLE &&
         !ui_snapshot.time_sync_status[0]);
  for (unsigned choice = 0; choice <= NET_TIME_SOURCES; ++choice) {
    test_time_source = choice;
    time_controls(APP_UI_SYNC_TIME);
    assert(net_time_result()->state == NET_TIME_IDLE);
  }
  test_time_source = 0;
}

static void settings_preview_and_save(void) {
  static char history[LOG_SCROLLBACK_MIN];
  event_log_init(&runtime_log, 0, history, sizeof(history));
  preferences_initialized = true;
  exit_requested = false;
  ui_settings = (AppUiSettings){.values = {.brightness = 0.4f,
                                           .passive_first = 50010,
                                           .passive_last = 50073,
                                           .display_level = 2,
                                           .file_level = 3,
                                           .port = 2121,
                                           .mdns_hostname = "firmftp",
                                           .log_file_max_bytes = 1048576,
                                           .log_keep_files = 8,
                                           .write_protect = 1,
                                           .max_sessions = 4,
                                           .scrollback_bytes = 196608},
                                .brightness = {20, 117, true},
                                .available = true};
  saved_preferences = ui_settings.values;
  native_config = (FtpConfig){.port = 2121,
                              .first = 50010,
                              .last = 50073,
                              .sessions = 4,
                              .mdns_hostname = "firmftp"};
  edited_settings = ui_settings.values;
  edited_settings.brightness = 0.35f;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  edited_settings_ready = false;
  assert(brightness_applied == 54 && ui_settings.dirty);
  assert(!strcmp(ui_settings.status,
                 "Unsaved changes.\nActive now; save to keep."));
  edited_settings = ui_settings.values;
  edited_settings.brightness = 0.4f;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  edited_settings_ready = false;
  assert(brightness_applied == 59 && !ui_settings.dirty);
  assert(!strcmp(ui_settings.status, "No unsaved changes."));
  // A staged log theme reaches the viewer at once and waits for Save to be
  // kept; an index outside the list is refused before it is shown.
  test_log_theme = 99;
  edited_settings = ui_settings.values;
  edited_settings.log_theme = 2;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  edited_settings_ready = false;
  assert(test_log_theme == 2 && ui_settings.values.log_theme == 2);
  assert(ui_settings.dirty && saved_preferences.log_theme == 0);
  assert(!strcmp(ui_settings.status,
                 "Unsaved changes.\nActive now; save to keep."));
  edited_settings = ui_settings.values;
  edited_settings.log_theme = SETTINGS_LOG_THEMES;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  edited_settings_ready = false;
  assert(test_log_theme == 2 && ui_settings.values.log_theme == 2);
  edited_settings = ui_settings.values;
  edited_settings.log_theme = 0;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  edited_settings_ready = false;
  assert(test_log_theme == 0 && !ui_settings.dirty);
  settings_controls(APP_UI_FILE_LEVEL);
  assert(runtime_log.file_level == LOG_ERROR && runtime_log.level == LOG_INFO);
  settings_controls(APP_UI_DISPLAY_LEVEL);
  assert(runtime_log.level == LOG_DEBUG && runtime_log.file_level == LOG_ERROR);
  new_model = true;
  edited_settings = ui_settings.values;
  edited_settings.new3ds_boost = 1;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  edited_settings_ready = false;
  assert(ui_settings.dirty && !mode_changes);
  assert(strstr(ui_settings.status, "Save to apply"));
  settings_accept = false;
  settings_controls(APP_UI_SAVE_SETTINGS);
  assert(!ui_settings.saving && ui_settings.dirty);
  settings_accept = true;
  settings_controls(APP_UI_SAVE_SETTINGS);
  assert(ui_settings.saving && submitted_settings.brightness == 0.4f);
  edited_settings = ui_settings.values;
  edited_settings.brightness = 0.35f;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  edited_settings_ready = false;
  assert(ui_settings.values.brightness ==
         0.4f);  // No edits race an accepted save.
  settings_completion = true;
  settings_error = RES_FR_DISK_ERR;
  settings_controls(APP_UI_NONE);
  assert(!mode_changes);
  assert(!ui_settings.saving && ui_settings.dirty);
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_completion = true;
  settings_error = 0;
  settings_controls(APP_UI_NONE);
  assert(!ui_settings.saving && !ui_settings.dirty);
  assert(!strcmp(ui_settings.status, "Saved. Settings active."));
  assert(mode_changes == 1 && boost_enabled);
  assert(!ftp_settings_applying);
  new_model = false;
  assert(!memcmp(
      &saved_preferences, &ui_settings.values, sizeof(saved_preferences)));
  strcpy(native_config.user, "old-user");
  strcpy(native_config.password, "old-password");
  native_config.writes = true;
  native_config.unlocked = false;
  keyboard_edit =
      (SettingsLogin){.fields = SETTINGS_USERNAME, .username = "new-user"};
  settings_controls(APP_UI_EDIT_LOGIN);
  keyboard_edit =
      (SettingsLogin){.fields = SETTINGS_PASSWORD, .password = "new-password"};
  settings_controls(APP_UI_EDIT_LOGIN);
  assert(ui_settings.dirty && pending_login.fields == 3);
  assert(!strcmp(ui_settings.status, "Unsaved login.\nSave to apply."));
  assert(!strcmp(native_config.user, "old-user") && !credential_updates);
  settings_controls(APP_UI_SAVE_SETTINGS);
  assert(!strcmp(submitted_login.password, "new-password"));
  settings_error = RES_FR_DISK_ERR;
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  assert(ui_settings.dirty && pending_login.fields == 3);
  assert(!strcmp(native_config.password, "old-password") &&
         !credential_updates);
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_error = 0;
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  assert(!ui_settings.dirty && !pending_login.fields &&
         credential_updates == 1);
  assert(!strcmp(native_config.user, "new-user"));
  assert(!strcmp(native_config.password, "new-password"));
  assert(!strcmp(ui_settings.username, "new-user"));
  assert(!strcmp(ui_settings.status, "Saved.\nNew logins updated."));
  assert(native_config.writes && !native_config.unlocked);
  keyboard_edit =
      (SettingsLogin){.fields = SETTINGS_PASSWORD, .password = "unsaved"};
  settings_controls(APP_UI_EDIT_LOGIN);
  exit_requested = true;
  edited_settings = ui_settings.values;
  edited_settings.brightness = 0.35f;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  edited_settings_ready = false;
  assert(ui_settings.values.brightness == 0.4f);
  const SettingsLogin empty_login = {0};
  assert(!memcmp(&pending_login, &empty_login, sizeof(pending_login)));
}

static void service_settings_stay_staged(void) {
  test_ftp.running = false;
  exit_requested = false;
  preferences_initialized = true;
  settings_accept = true;
  ui_settings.values = (SettingsValues){.brightness = 0.4f,
                                        .passive_first = 50010,
                                        .passive_last = 50073,
                                        .display_level = 2,
                                        .file_level = 3,
                                        .port = 2121,
                                        .mdns_hostname = "firmftp",
                                        .log_file_max_bytes = 1048576,
                                        .log_keep_files = 8,
                                        .write_protect = 1,
                                        .max_sessions = 4,
                                        .scrollback_bytes = 196608};
  saved_preferences = ui_settings.values;
  ui_settings.dirty = ui_settings.saving = false;
  native_config.sessions = 4;
  native_config.port = 2121;
  native_config.first = 50010;
  native_config.last = 50073;
  strcpy(native_config.mdns_hostname, "firmftp");
  ui_settings.values.passive_first = 50010;
  ui_settings.values.passive_last = 50073;
  native_config.unlocked = false;
  native_config.port = native_config.first = native_config.last = 0;
  settings_controls(APP_UI_NONE);
  assert(ui_settings.values.passive_first == 50010 &&
         ui_settings.values.passive_last == 50073);
  native_config.sessions = 4;
  native_config.port = 2121;
  native_config.first = 50010;
  native_config.last = 50073;
  LogFile *file_owner = runtime_log.file;
  edited_settings = ui_settings.values;
  edited_settings.port = 50010;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  assert(ui_settings.dirty && ui_settings.values.port == 50010);
  assert(!strcmp(ui_settings.status, "Unsaved changes.\nSave to restart FTP."));
  settings_controls(APP_UI_SAVE_SETTINGS);
  assert(!ui_settings.saving && strstr(ui_settings.status, "Invalid ports"));
  edited_settings.passive_first = 51000;
  edited_settings.passive_last = 51001;  // Not enough for four sessions.
  edited_settings.port = 2222;
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  settings_controls(APP_UI_SAVE_SETTINGS);
  assert(!ui_settings.saving && strstr(ui_settings.status, "Invalid ports"));
  edited_settings.passive_last = 51031;
  strcpy(edited_settings.mdns_hostname, "other-console");
  edited_settings.log_file_max_bytes = 8192;
  edited_settings.log_keep_files = 2;
  strcpy(edited_settings.timezone, "America/Los_Angeles");
  edited_settings_ready = true;
  settings_controls(APP_UI_EDIT_SETTINGS);
  settings_controls(APP_UI_FILE_TOGGLE);
  assert(ui_settings.dirty && ui_settings.values.log_file);
  settings_controls(APP_UI_SAVE_SETTINGS);
  assert(ui_settings.saving && submitted_settings.port == 2222);
  settings_completion = true;
  settings_error = RES_FR_DISK_ERR;
  settings_controls(APP_UI_NONE);
  assert(ui_settings.dirty && native_config.port == 2121);
  assert(strcmp(native_config.timezone, "America/Los_Angeles"));
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_completion = true;
  settings_error = 0;
  settings_controls(APP_UI_NONE);
  assert(ui_settings.saving && ftp_settings_applying);
  settings_controls(APP_UI_NONE);
  assert(!ui_settings.dirty && !ui_settings.saving);
  assert(native_config.port == 2222 &&
         !strcmp(native_config.mdns_hostname, "other-console"));
  assert(!native_config.unlocked && runtime_log.file == file_owner);
  assert(saved_preferences.log_keep_files == 2);
  // Both the FTP endpoint and log retention apply on Save.
  native_config.first = 51000;
  native_config.last = 51031;
  native_config.port = 2222;
  strcpy(native_config.mdns_hostname, "other-console");
  assert(applied_keep == 2);
  assert(!strcmp(native_config.timezone, "America/Los_Angeles"));
}

static void live_policy_save(void) {
  exit_requested = false;
  ui_settings.values = saved_preferences;
  ui_settings.values.write_protect = 1;
  ui_settings.values.direct_uploads = native_config.direct_uploads;
  bool old_direct = native_config.direct_uploads;
  settings_controls(APP_UI_WRITE_PROTECT);
  settings_controls(APP_UI_UPLOAD_MODE);
  assert(!strcmp(ui_settings.status, "Unsaved changes.\nSave to apply."));
  assert(!native_config.always_writable &&
         native_config.direct_uploads == old_direct);
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_error = RES_FR_DISK_ERR;
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  assert(!native_config.always_writable &&
         native_config.direct_uploads == old_direct);
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_error = 0;
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  assert(native_config.always_writable && native_config.unlocked);
  assert(native_config.direct_uploads != old_direct);
  settings_controls(APP_UI_WRITE_PROTECT);
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  assert(!native_config.always_writable && !native_config.unlocked);
}

static void service_restart_consent(void) {
  exit_requested = false;
  ui_settings.values = saved_preferences;
  ui_settings.values.port = native_config.port + 1;
  ui_settings.dirty = true;
  test_ftp.running = true;
  override_network = settings_network.ready = true;
  unsigned saves = settings_submissions, starts = server_starts,
           stops = server_stops;
  settings_controls(APP_UI_SAVE_SETTINGS);
  assert(ui_settings.confirm_ftp_restart && settings_submissions == saves &&
         server_stops == stops);
  settings_controls(APP_UI_CANCEL_FTP_SAVE);
  assert(!ui_settings.confirm_ftp_restart && ui_settings.dirty &&
         test_ftp.running);
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_controls(APP_UI_CONFIRM_FTP_SAVE);
  assert(ui_settings.saving && settings_submissions == saves + 1);
  settings_error = RES_FR_DISK_ERR;
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  assert(test_ftp.running && server_stops == stops);
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_controls(APP_UI_CONFIRM_FTP_SAVE);
  settings_error = 0;
  settings_completion = true;
  server_drained = false;
  uint16_t old_port = native_config.port;
  settings_controls(APP_UI_NONE);
  settings_controls(APP_UI_NONE);
  assert(ftp_settings_applying && native_config.port == old_port &&
         server_starts == starts);
  server_drained = true;
  storage_safe = false;
  settings_controls(APP_UI_NONE);
  assert(ftp_settings_applying && server_starts == starts);
  storage_safe = true;
  settings_controls(APP_UI_NONE);
  assert(!ftp_settings_applying && test_ftp.running &&
         server_starts == starts + 1);
  assert(native_config.port == old_port + 1);
  // Failed new listener restores the old endpoint; saved settings remain
  // retryable.
  ui_settings.values.port++;
  ui_settings.dirty = true;
  settings_controls(APP_UI_SAVE_SETTINGS);
  settings_controls(APP_UI_CONFIRM_FTP_SAVE);
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  restart_failures = 1;
  settings_controls(APP_UI_NONE);
  assert(test_ftp.running && ui_settings.dirty &&
         native_config.port == old_port + 1);
  assert(strstr(ui_settings.status, "Old FTP settings active"));
  override_network = false;
}

static void settings_poweroff(void) {
  ftp_native_set_server_settings(&saved_preferences);
  exit_requested = shutdown_after_save = false;
  ui_settings.saving = false;
  settings_completion = false;
  settings_erase(&pending_login, sizeof(pending_login));
  ui_settings.values = saved_preferences;
  ui_settings.values.brightness = 0.25f;
  ui_settings.dirty = true;
  settings_accept = false;
  settings_controls(APP_UI_SAVE_AND_SHUTDOWN);
  assert(!exit_requested && !shutdown_after_save && !ui_settings.saving);
  assert(strstr(ui_settings.status, "Storage busy"));

  settings_accept = true;
  uint32_t port = ui_settings.values.port;
  ui_settings.values.port = ui_settings.values.passive_first;
  settings_controls(APP_UI_SAVE_AND_SHUTDOWN);
  assert(!exit_requested && !shutdown_after_save && !ui_settings.saving);
  assert(strstr(ui_settings.status, "Invalid ports"));
  ui_settings.values.port = port;

  settings_controls(APP_UI_SAVE_AND_SHUTDOWN);
  assert(shutdown_after_save && ui_settings.saving && !exit_requested);
  unsigned submitted = settings_submissions;
  settings_controls(APP_UI_NONE);
  settings_controls(APP_UI_SAVE_AND_SHUTDOWN);
  assert(settings_submissions == submitted && !exit_requested);
  settings_completion = true;
  settings_error = RES_FR_DISK_ERR;
  settings_controls(APP_UI_NONE);
  assert(!exit_requested && !shutdown_after_save && ui_settings.dirty);
  assert(strstr(ui_settings.status, "Changes not saved"));

  settings_controls(APP_UI_SAVE_AND_SHUTDOWN);
  assert(shutdown_after_save && ui_settings.saving);
  settings_controls(APP_UI_CANCEL_SHUTDOWN);
  assert(!shutdown_after_save && ui_settings.saving && !exit_requested);
  settings_completion = true;
  settings_error = RES_OK;
  settings_controls(APP_UI_NONE);
  assert(!exit_requested && !ui_settings.dirty && !ui_settings.saving);

  // Joining an already accepted ordinary Save must not submit a second write.
  ui_settings.values.brightness = 0.4f;
  ui_settings.dirty = true;
  settings_controls(APP_UI_SAVE_SETTINGS);
  submitted = settings_submissions;
  settings_controls(APP_UI_SAVE_AND_SHUTDOWN);
  assert(shutdown_after_save && ui_settings.saving && !exit_requested);
  assert(settings_submissions == submitted);
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  assert(exit_requested && !ui_settings.dirty && !ui_settings.saving);
  assert(!shutdown_after_save && !native_config.unlocked);

  // A save completed while the dialog was waiting: power off without a write.
  exit_requested = false;
  submitted = settings_submissions;
  settings_controls(APP_UI_SAVE_AND_SHUTDOWN);
  assert(exit_requested && !shutdown_after_save);
  assert(settings_submissions == submitted);

  // A transfer begins after Save and power off, before the SD reply.
  reset_input();
  test_ftp.running = true;
  ui_settings.values.brightness = 0.5f;
  ui_settings.dirty = true;
  settings_controls(APP_UI_SAVE_AND_SHUTDOWN);
  assert(ui_settings.saving && shutdown_after_save);
  test_ftp.transferring = true;
  settings_completion = true;
  settings_controls(APP_UI_NONE);
  assert(!exit_requested && !shutdown_after_save && !ui_settings.saving &&
         interruption_prompts == 1);
  test_ui_action = APP_UI_CANCEL_SHUTDOWN;
  assert(!pump() && test_ftp.transferring && !exit_requested);
  test_ui_action = APP_UI_SHUTDOWN;
  assert(!pump() && interruption_prompts == 2 && test_ftp.transferring);
  test_ui_action = APP_UI_CONFIRM_INTERRUPTION;
  assert(pump() && exit_requested);

  // START is inert; only the UI can request poweroff during service.
  reset_input();
  test_keys = KEY_START;
  assert(!pump() && !exit_requested);
  test_ui_action = APP_UI_SHUTDOWN;
  assert(pump() && exit_requested);
  reset_input();
}

static void monitor_transfers(void) {
  TransferMonitor monitor = {0};
  AppUiTransfer transfer;
  FtpClientView client = {.transferring = true,
                          .transfer_id = 1,
                          .bytes = 100,
                          .download_total = 5000,
                          .path = "/private/file"};
  transfer_monitor_client(&monitor, 0, &client, UINT32_MAX - 499, &transfer);
  assert(!transfer.rate_valid && !strcmp(transfer.filename, "file"));
  client.bytes += 1234;
  transfer_monitor_client(&monitor, 0, &client, 500, &transfer);
  assert(transfer.rate_valid && transfer.bytes_per_second == 1234);
  transfer_monitor_client(&monitor, 1, &client, 500, &transfer);
  assert(!transfer.rate_valid);
  transfer_monitor_client(&monitor, 0, &client, 1500, &transfer);
  assert(transfer.rate_valid && !transfer.bytes_per_second);
  ++client.transfer_id;
  client.bytes += 200;
  transfer_monitor_client(&monitor, 0, &client, 2500, &transfer);
  assert(!transfer.rate_valid);
  FtpEvent event = {.type = FTP_EVENT_TRANSFER_DONE,
                    .transfer = FTP_TRANSFER_LIST,
                    .path = "/private/name"};
  transfer_monitor_event(&monitor, &event);
  assert(!monitor.recent_count);
  event.transfer = FTP_TRANSFER_UPLOAD;
  for (unsigned i = 0; i < APP_UI_RECENT_FILES + 1; ++i) {
    event.bytes = i;
    transfer_monitor_event(&monitor, &event);
  }
  assert(monitor.recent_count == APP_UI_RECENT_FILES &&
         monitor.recent[0].bytes == APP_UI_RECENT_FILES &&
         monitor.recent[APP_UI_RECENT_FILES - 1].bytes == 1 &&
         !strcmp(monitor.recent[0].filename, "name"));
  event.type = FTP_EVENT_TRANSFER_FAILED;
  event.code = 226;
  transfer_monitor_event(&monitor, &event);
  assert(monitor.recent[0].cancelled && !monitor.recent[0].failed);
  event.code = 450;
  event.failure_result = FTP_FS_BUSY;
  transfer_monitor_event(&monitor, &event);
  assert(monitor.recent[0].failed && strstr(monitor.recent[0].reason, "busy"));
}

static unsigned captures, notices;
static bool screenshot_accepted, screenshot_complete;
static uint16_t dummy_pixel;
void *GFX_getBuffer(GfxLcd lcd, GfxSide side) {
  assert((lcd == GFX_LCD_TOP || lcd == GFX_LCD_BOT) && side == GFX_SIDE_LEFT);
  return &dummy_pixel;
}
bool app_ui_screenshot(bool pressed) {
  return pressed;
}
void app_ui_screenshot_notice(const char *message) {
  assert(message && *message);
  ++notices;
}
uint8_t *screenshot_encode(const uint16_t *top,
                           const uint16_t *bottom,
                           size_t *size) {
  assert(top && bottom);
  ++captures;
  *size = 32;
  return aligned_alloc(32, 32);
}
bool screenshot_submit_native(uint8_t *data, size_t size) {
  assert(size == 32 && data);
  if (!screenshot_accepted) {
    return false;
  }
  free(data);
  return true;
}
bool screenshot_result_native(uint32_t *result) {
  *result = 0;
  return screenshot_complete;
}
static void power_management(void) {
  reset_input();
  test_ftp.running = test_ftp.transferring = true;
  display_power = (DisplayPower){0};
  preferences_initialized = true;
  ui_settings.brightness = (BrightnessLimits){16, 142, true};
  ui_settings.values.brightness = 0.5f;
  ui_settings.values.screen_timeout_seconds = 30;
  elapsed_ticks = UINT32_MAX - 10000;
  last_ticks = test_clock;
  assert(!pump() && !dark);
  uint32_t start = display_power.last_activity_ms;
  elapsed_ticks = start + 14998u;
  last_ticks = test_clock;
  assert(!pump() && !display_power.dimmed);
  assert(!pump() && display_power.dimmed && brightness_applied == 16);
  elapsed_ticks = start + 29999u;
  last_ticks = test_clock;
  assert(!pump() && dark && cancelled_gestures == 1);
  assert(!pump() && dark && test_ftp.running && test_ftp.transferring);
  test_keys = KEY_A;
  assert(!pump() && !dark && !ui_down && !ui_held && brightness_applied == 79);
  assert(!pump() && !ui_held);
  test_keys = 0;
  assert(!pump());
  test_keys = KEY_A;
  assert(!pump() && ui_down == KEY_A);
  test_keys = 0;
  ui_settings.values.screen_timeout_seconds = 0;
  elapsed_ticks += 900000;
  assert(!pump() && !dark && !display_power.dimmed);
  lid_closed = true;
  shell_events =
      MCU_IRQ_SHELL_CLOSE | MCU_IRQ_SHELL_OPEN | MCU_IRQ_BATT_CHARGE_START;
  test_touch = (TouchSample){true, 240, 181};
  assert(!pump() && dark && !ui_pressed &&
         shell_events == MCU_IRQ_BATT_CHARGE_START);
  lid_closed = false;
  shell_events |= MCU_IRQ_SHELL_OPEN;
  assert(!pump() && !dark && !ui_pressed);
  assert(!pump() && !ui_pressed);
  test_touch.pressed = false;
  assert(!pump());
  test_touch.pressed = true;
  assert(!pump() && ui_pressed);
  test_touch.pressed = false;
  ui_settings.values.screen_timeout_seconds = 30;
  elapsed_ticks += 30001;
  assert(!pump() && dark);
  test_touch.pressed = true;
  assert(!pump() && !dark && !ui_pressed);
  test_touch.pressed = false;
  assert(!pump());
  lid_closed = true;
  shell_events = MCU_IRQ_SHELL_CLOSE;
  assert(!pump() && dark);
  lid_closed = false;
  elapsed_ticks += 1000;
  assert(!pump() && !dark);  // Missed open edge.
  ui_settings.values.brightness = 0;
  elapsed_ticks += 16000;
  assert(!pump() && !display_power.dimmed);
  test_keys = KEY_A;
  assert(!pump() && ui_down == KEY_A);  // No invisible wake at 0%.
  test_keys = 0;
  mounted = true;
  elapsed_ticks += 31000;
  assert(!pump() && dark);
  shell_events = MCU_IRQ_HOME_PRESS;
  assert(!pump() && !dark && !captures);
  shell_events = MCU_IRQ_HOME_RELEASE;
  assert(!pump() && !captures);
  shell_events = MCU_IRQ_HOME_PRESS | MCU_IRQ_BATT_CHARGE_START;
  assert(!pump() && captures == 1 && shell_events == MCU_IRQ_BATT_CHARGE_START);
  screenshot_accepted = true;
  assert(!pump() && captures == 1 && !notices);
  screenshot_complete = true;
  assert(!pump() && captures == 1 && notices == 1);
  shell_events = MCU_IRQ_HOME_PRESS;
  assert(!pump() && captures == 1);
  shell_events = MCU_IRQ_HOME_RELEASE;
  assert(!pump());
  shell_events = MCU_IRQ_HOME_PRESS | MCU_IRQ_HOME_RELEASE;
  screenshot_accepted = false;
  assert(!pump() && captures == 2);
  elapsed_ticks += 3000;
  assert(!pump() && notices == 2);

  // A POWER press must not carry touch, A, or HOME into the prompt.
  test_keys = KEY_A;
  test_touch = (TouchSample){true, 145, 151};
  shell_events = MCU_IRQ_POWER_PRESS | MCU_IRQ_HOME_PRESS |
                 MCU_IRQ_HOME_RELEASE | MCU_IRQ_BATT_CHARGE_START;
  assert(!pump() && power_prompts == 1 && power_prompt_transferring &&
         !ui_pressed && !ui_down && !ui_held && captures == 2 &&
         shell_events == MCU_IRQ_BATT_CHARGE_START);
  assert(!pump() && !ui_pressed && !ui_held && power_prompts == 1);
  test_keys = 0;
  test_touch.pressed = false;
  test_ui_action = APP_UI_CANCEL_SHUTDOWN;
  assert(!pump() && !shutdown_after_save);
  elapsed_ticks += 20000;
  assert(!pump() && !exit_requested && test_ftp.transferring);
  lid_closed = true;
  shell_events = MCU_IRQ_SHELL_CLOSE | MCU_IRQ_POWER_PRESS;
  assert(!pump() && dark && power_prompts == 1);
  lid_closed = false;
  shell_events = MCU_IRQ_SHELL_OPEN;
  assert(!pump() && !dark);
  elapsed_ticks += 31000;
  assert(!pump() && dark);
  test_ftp.transferring = false;
  shell_events = MCU_IRQ_POWER_PRESS;
  assert(!pump() && !dark && power_prompts == 2 && !power_prompt_transferring);
  // The user saw an idle prompt, but a transfer began before acceptance.
  unsigned warnings = interruption_prompts;
  test_ftp.transferring = true;
  test_ui_action = APP_UI_SHUTDOWN;
  assert(!pump() && interruption_prompts == warnings + 1);
  test_ui_action = APP_UI_CANCEL_SHUTDOWN;
  assert(!pump() && test_ftp.transferring);
  mounted = false;
  assert(!display_power_warning(&display_power, false, 0, false, true));
  assert(!display_power_warning(&display_power, true, 10, false, false));
  assert(display_power_warning(&display_power, true, 10, false, true));
  assert(!display_power_warning(&display_power, true, 9, false, true));
  assert(!display_power_warning(&display_power, true, 9, true, true));
  assert(display_power_warning(&display_power, true, 9, false, true));
}

static void emergency_poweroff(void) {
  reset_input();
  diagnostic_reset(LOG_DEBUG, LOG_DEBUG);
  mounted = true;
  test_ftp.running = test_ftp.transferring = true;
  unsigned prompts = power_prompts;
  unsigned warnings = interruption_prompts;
  shell_events = MCU_IRQ_POWER_PRESS;
  assert(!pump() && power_prompts == prompts + 1);
  test_ui_action = APP_UI_CANCEL_SHUTDOWN;
  assert(!pump());
  // Once the MCU's countdown has started even a dismissed prompt, closed
  // lid or in-flight settings save cannot defer cleanup.
  lid_closed = true;
  shutdown_after_save = true;
  test_ui_action = APP_UI_UNLOCK;
  shell_events = MCU_IRQ_POWER_HELD | MCU_IRQ_HOME_PRESS;
  assert(pump() && emergency_shutdown && exit_requested &&
         !shutdown_after_save);
  assert(!unlocks && emergency_starts == 1 && !power_cleanups);
  assert(!strcmp(emergency_cause, "POWER held"));
  assert(interruption_prompts == warnings && power_prompts == prompts + 1);
  test_ui_action = APP_UI_CANCEL_SHUTDOWN;
  assert(pump() && emergency_starts == 1);
  test_ftp.transferring = false;
  uint64_t queued = diagnostic_file.queued;
  finish_storage();
  assert(!mounted && power_cleanups == 1 && final_flushes == 1);
  assert(diagnostic_file.queued == queued);  // No bulky diagnostic dump.

  reset_input();
  lid_closed = false;
  shell_events = MCU_IRQ_POWER_PRESS | MCU_IRQ_POWER_HELD;
  assert(pump() && emergency_shutdown && power_prompts == prompts + 1);
  finish_storage();  // No SD was mounted.
  assert(power_cleanups == 1 && !unmounts);

  reset_input();
  mounted = exit_requested = true;
  finish_storage();
  assert(!mounted && unmounts == 1 && diagnostic_file.queued > queued);
}

// The saved options decide how the application reacts to the MCU's alarm:
// a write lock that only charging releases, and the same emergency cleanup
// as a held POWER button.
static void battery_protection(void) {
  reset_input();
  diagnostic_reset(LOG_DEBUG, LOG_DEBUG);
  battery_guard = (BatteryGuard){0};
  battery_emergency = test_battery_locked = false;
  test_ftp.running = true;
  native_config.writes = true;
  native_config.always_writable = false;
  test_system_status =
      (AppUiSystemStatus){.battery_valid = true, .battery_percent = 4};
  // Nothing is decided before the configuration supplies the options; the
  // alarm stays latched for the first later reading.
  preferences_initialized = false;
  test_battery_alarm = true;
  ui_update();
  assert(test_battery_alarm && !test_battery_locked && !battery_emergency);
  preferences_initialized = true;
  saved_preferences.low_battery_lock = 0;
  saved_preferences.critical_battery_drain = 0;
  ui_update();
  assert(!test_battery_alarm && !test_battery_locked && !battery_emergency);

  // 10% alarm: the existing warning only.
  saved_preferences.low_battery_lock = 1;
  saved_preferences.critical_battery_drain = 1;
  battery_guard = (BatteryGuard){.discharging = true};
  test_system_status.battery_percent = 10;
  test_battery_alarm = true;
  native_config.unlocked = true;
  ui_update();
  assert(!test_battery_locked && native_config.unlocked &&
         !ui_snapshot.battery_locked);
  // 5% alarm: new writes are refused and a local unlock cannot override it.
  test_system_status.battery_percent = 5;
  test_battery_alarm = true;
  ui_update();
  assert(test_battery_locked && !native_config.unlocked &&
         ui_snapshot.battery_locked && !ui_snapshot.writes_allowed);
  test_ui_action = APP_UI_UNLOCK;
  assert(!pump() && !unlocks && !native_config.unlocked);
  test_ui_action = APP_UI_NONE;
  // Charging releases it; protection still needs the local unlock.
  test_system_status.charging = true;
  ui_update();
  assert(!test_battery_locked && !native_config.unlocked &&
         !ui_snapshot.battery_locked);
  test_ui_action = APP_UI_UNLOCK;
  assert(!pump() && unlocks == 1 && native_config.unlocked);
  test_ui_action = APP_UI_NONE;
  // With protection off, writes resume as soon as the lock is released.
  native_config.always_writable = true;
  test_system_status.charging = false;
  test_system_status.battery_percent = 6;
  test_battery_alarm = true;
  ui_update();
  assert(test_battery_locked && !native_config.unlocked);
  test_system_status.charging = true;
  ui_update();
  assert(!test_battery_locked && native_config.unlocked);
  // Saving the option off releases a held lock on the next sample.
  test_system_status.charging = false;
  test_system_status.battery_percent = 5;
  test_battery_alarm = true;
  ui_update();
  assert(test_battery_locked);
  saved_preferences.low_battery_lock = 0;
  ui_update();
  assert(!test_battery_locked);

  // 0% alarm with the drain disabled: nothing interrupts service.
  saved_preferences.critical_battery_drain = 0;
  test_system_status.battery_percent = 0;
  test_battery_alarm = true;
  ui_update();
  assert(!battery_emergency && !test_battery_locked);
  assert(!pump() && !emergency_shutdown);
  // Enabled: the next pump starts emergency cleanup, exactly once, with no
  // prompt, and storage is prepared for power loss instead of a full unmount.
  saved_preferences.critical_battery_drain = 1;
  mounted = true;
  unsigned starts = emergency_starts, cleanups = power_cleanups;
  unsigned prompts = power_prompts, flushes = final_flushes;
  test_battery_alarm = true;
  ui_update();
  assert(battery_emergency && !emergency_shutdown && !exit_requested);
  assert(pump() && emergency_shutdown && exit_requested &&
         emergency_starts == starts + 1 && power_prompts == prompts);
  assert(!strcmp(emergency_cause, "battery critical"));
  assert(pump() && emergency_starts == starts + 1);
  finish_storage();
  assert(!mounted && power_cleanups == cleanups + 1 &&
         final_flushes == flushes + 1);
  battery_emergency = false;
  battery_guard = (BatteryGuard){0};
  test_system_status = (AppUiSystemStatus){0};
  native_config.always_writable = false;
}

static void card_removal(void) {
  reset_input();
  diagnostic_reset(LOG_DEBUG, LOG_DEBUG);
  mounted = ipc_started = true;
  test_ftp.running = test_ftp.transferring = true;
  ui_system_status.wifi = APP_UI_WIFI_CONNECTED;
  ui_system_status.storage_total_valid = true;
  display_power = (DisplayPower){.off = true};
  dark = true;
  lid_closed = false;
  test_touch.pressed = false;
  test_keys = KEY_A;
  shell_events = MCU_IRQ_HOME_PRESS;
  unsigned screenshots = captures;
  test_ui_action = APP_UI_UNLOCK;
  shutdown_after_save = true;
  eject_signal = true;
  assert(pump() && exit_requested && sd_removed && !emergency_shutdown);
  assert(!shutdown_after_save && !unlocks && screenshots == captures);
  eject_signal = false;
  assert(pump() && logger_abandons == 1);
  unsigned flushes = final_flushes, closes = unmounts,
           cleanups = power_cleanups;
  finish_storage();
  assert(!mounted && flushes == final_flushes && closes == unmounts &&
         cleanups == power_cleanups);
  wait_for_eject_poweroff();
  assert(eject_notifications == 1 && eject_waits == 3);
  assert(presented_system_status.wifi == APP_UI_WIFI_OFFLINE &&
         !presented_system_status.storage_total_valid);
}

int main(void) {
  static char scrollback[LOG_SCROLLBACK_MIN];
  event_log_init(&runtime_log, 0, scrollback, sizeof(scrollback));
  startup_failure();
  configuration_fallback();
  reload_ownership();
  input_priority();
  history_accounting();
  saved_credential_handoff();
  network_configuration_lifetimes();
  diagnostic_snapshots();
  saved_scan_diagnostics();
  ui_telemetry_ownership();
  ui_failure_messages();
  settings_preview_and_save();
  live_policy_save();
  service_settings_stay_staged();
  service_restart_consent();
  settings_poweroff();
  monitor_transfers();
  power_management();
  emergency_poweroff();
  battery_protection();
  card_removal();
  puts(
      "Native lifecycle: shutdown priority, reload ownership, evicted-history "
      "totals, saved credential handoff and diagnostic snapshots PASS");
}

TouchCalibration native_touch_calibration;
uint32_t touch_calibration_load_native(const char *path, bool (*cancel)(void)) {
  (void)path;
  (void)cancel;
  return 1;
}
bool touch_native_init(void) {
  return false;
}
TouchSample touch_native_poll(uint32_t ms) {
  (void)ms;
  return test_touch;
}
void app_ui_touch(bool pressed, unsigned x, unsigned y) {
  (void)x;
  (void)y;
  ui_pressed = pressed;
}
void app_ui_confirm_interruption(void) {
  ++interruption_prompts;
}
void app_ui_power_pressed(bool transferring) {
  ++power_prompts;
  power_prompt_transferring = transferring;
}
void app_ui_screen_off(void) {
  ++cancelled_gestures;
}
bool app_ui_init(AppUiFlush flush, uint32_t (*ms)(void)) {
  (void)flush;
  (void)ms;
  return false;
}
void app_ui_present(const AppUiSnapshot *snapshot) {
  (void)snapshot;
}
void app_ui_system_present(const AppUiSystemStatus *status) {
  presented_system_status = *status;
}
void ui_status_native_sample(uint32_t now,
                             int timezone_minutes,
                             bool refresh_storage,
                             AppUiSystemStatus *out) {
  (void)now;
  (void)timezone_minutes;
  status_refresh_storage = refresh_storage;
  *out = test_system_status;
}
bool ui_status_native_prepare_space(void) {
  return false;
}
void app_ui_poll(uint32_t held, uint32_t down, uint32_t ms) {
  if (eject_notifications && (down & KEY_A)) {
    test_ui_action = APP_UI_SHUTDOWN;
  }
  ui_held = held;
  ui_down = down;
  (void)ms;
}
bool app_ui_logs_focused(void) {
  return true;
}
uint64_t app_ui_disconnect_target(unsigned *slot) {
  *slot = 0;
  return 0;
}
AppUiAction app_ui_action(void) {
  AppUiAction action = test_ui_action;
  test_ui_action = APP_UI_NONE;
  return action;
}
unsigned app_ui_time_source(void) {
  return test_time_source;
}
void app_ui_log_theme(unsigned theme) {
  test_log_theme = theme;
  ++test_log_theme_calls;
}
void app_ui_password(const char *password) {
  (void)password;
}

bool test_ftp_server_client_view(unsigned slot, FtpClientView *view) {
  (void)slot;
  (void)view;
  return false;
}

void app_ui_settings_present(const AppUiSettings *settings) {
  (void)settings;
}
bool settings_result_native(uint32_t *result) {
  if (!settings_completion) {
    return false;
  }
  settings_completion = false;
  *result = settings_error;
  return true;
}
bool settings_submit_login_native(const SettingsValues *values,
                                  const SettingsLogin *login) {
  ++settings_submissions;
  submitted_login = *login;
  submitted_settings = *values;
  return settings_accept;
}
void brightness_apply_native(unsigned luminance) {
  brightness_applied = luminance;
}
BrightnessLimits brightness_load_native(const char *path,
                                        bool (*cancel)(void)) {
  (void)path;
  (void)cancel;
  return brightness_fallback();
}

bool app_ui_take_login(SettingsLogin *login) {
  if (!keyboard_edit.fields) {
    return false;
  }
  *login = keyboard_edit;
  settings_erase(&keyboard_edit, sizeof(keyboard_edit));
  return true;
}
void ftp_native_set_timezone(const SettingsValues *values,
                             const TimeZone *zone) {
  native_config.zone = zone;
  native_config.timezone_offset_minutes = values->timezone_offset_minutes;
  memcpy(
      native_config.timezone, values->timezone, sizeof(native_config.timezone));
}
void ftp_native_set_policy(bool write_protect, bool direct_uploads) {
  if (!native_config.writes ||
      native_config.always_writable != !write_protect) {
    native_config.writes = true;
    native_config.always_writable = !write_protect;
    native_config.unlocked = !write_protect;
  }
  native_config.direct_uploads = direct_uploads;
}
bool ftp_native_set_login(const SettingsLogin *login) {
  assert(settings_login_valid(login));
  if (login->fields & SETTINGS_USERNAME) {
    memcpy(native_config.user, login->username, sizeof(native_config.user));
  }
  if (login->fields & SETTINGS_PASSWORD) {
    memcpy(native_config.password,
           login->password,
           sizeof(native_config.password));
  }
  return true;
}
void test_ftp_server_credentials_changed(void) {
  ++credential_updates;
}

bool app_ui_take_settings(SettingsValues *values) {
  if (!edited_settings_ready) {
    return false;
  }
  *values = edited_settings;
  edited_settings_ready = false;
  return true;
}

// Updater storage is a separate explicit local action; this lifecycle harness
// never authorizes an installation. Its transaction tests exercise the owner.
bool update_submit_native(const void *image,
                          size_t size,
                          const UpdateManifest *manifest,
                          bool fallback) {
  (void)image;
  (void)size;
  (void)manifest;
  (void)fallback;
  return false;
}
bool update_path_submit_native(void) {
  return false;
}
const char *update_path_native(void) {
  return "";
}
bool update_result_native(uint32_t *result) {
  (void)result;
  return false;
}
