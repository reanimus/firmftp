/* SPDX-License-Identifier: GPL-3.0-only */
// Exercise the native application's actual static handoffs. Only hardware,
// storage and the live FTP result boundary are replaced; no parallel lifecycle.
#include <assert.h>
#include <stdlib.h>
#include "arm11/drivers/hid.h"
#undef REG_HID_PAD
static unsigned test_keys;
#define REG_HID_PAD test_keys
#define ftp_server_result test_ftp_server_result
#define main firmftp_native_main
#include "../../source/arm11/main.c"
#undef main
#undef ftp_server_result

EventLog runtime_log;
const char *platform_stage;
static FtpResult test_ftp;
static FtpConfig native_config;
static bool storage_safe = true, logger_busy;
static FtpIo test_storage;
static unsigned unlocks, opens, root_loads, saved_loads;
static uint32_t test_clock;
static Result read_error, close_error;
static const char *configuration =
    "schema=firmftp-v1\nexport_root=sd:/ftp/\nssid=Test\n"
    "wifi_passphrase=TestPassword\nmode=ftp\nusername=user\npassword=test\n"
    "port=2121\npassive_first=50010\npassive_last=50073\nmax_sessions=4\nallow_"
    "writes=1\n";
static SavedNetworks system_profiles;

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
u32 ee_printf(const char *fmt, ...) {
  (void)fmt;
  return 0;
}
void clock_native_poll(uint32_t now) {
  (void)now;
}
void clock_native_configure(int offset) {
  (void)offset;
}
void log_native_input(uint32_t held, uint32_t down) {
  (void)held;
  (void)down;
}
void log_native_poll(void) {
}
bool log_native_storage_busy(void) {
  return logger_busy;
}
void log_native_pause(void) {
}
void log_native_resume(void) {
}
void log_native_flush(bool finish) {
  (void)finish;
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
  return true;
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
  return 0;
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
  uint32_t seed = 42;
  WifiNonceIo nonce = {.ticks = credential_ticks,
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
  exit_requested = stop_requested = stop_notice = false;
  unlocks = 0;
  memset(&diagnostic_trigger, 0, sizeof(diagnostic_trigger));
  memset(&test_ftp, 0, sizeof(test_ftp));
}
static void input_priority(void) {
  const unsigned stopping[] = {
      KEY_START, KEY_B, KEY_START | KEY_B, KEY_START | KEY_L | KEY_R};
  for (unsigned i = 0; i < sizeof(stopping) / sizeof(stopping[0]); ++i) {
    reset_input();
    test_ftp.running = true;
    test_keys = stopping[i] | KEY_X;
    assert(pump());
    assert(!unlocks);
    if (stopping[i] & KEY_START) {
      assert(!diagnostic_trigger.emitted);
    }
    test_keys = 0;
    assert(pump());  // Stop remains latched after release.
    test_keys = KEY_X;
    assert(pump() && !unlocks);
  }
  reset_input();
  test_ftp.running = true;
  test_keys = KEY_X;
  assert(!pump() && unlocks == 1);
  assert(!pump() && unlocks == 1);  // Held X is not another edge.
  reset_input();
}
static void reload_ownership(void) {
  opens = root_loads = 0;
  storage_safe = false;
  memset(&settings, 0xa5, sizeof(settings));
  FirmftpConfig before = settings;
  assert(!reload_settings());
  assert(!opens && !root_loads &&
         !memcmp(&settings, &before, sizeof(settings)));
  storage_safe = true;
  logger_busy = true;
  assert(!reload_settings() && !opens && !root_loads);
  assert(!memcmp(&settings, &before, sizeof(settings)));
  logger_busy = false;
  memset(&settings, 0, sizeof(settings));
  assert(reload_settings());
  assert(opens == 1 && root_loads == 1);
  assert(all_zero(io_buffer, sizeof(io_buffer)));
  assert(all_zero(settings.passphrase, sizeof(settings.passphrase)));
  assert(all_zero(&settings.ftp, sizeof(settings.ftp)));
  assert(!all_zero(material.pmk, sizeof(material.pmk)));
  wifi_secret_clear(&material, sizeof(material));
  // Failed reads/closes cannot reach a replacement storage owner.
  for (unsigned error = 0; error < 2; ++error) {
    read_error = error == 0 ? 1 : 0;
    close_error = error == 1 ? 1 : 0;
    unsigned loads = root_loads;
    assert(!reload_settings() && root_loads == loads);
    assert(all_zero(io_buffer, sizeof(io_buffer)));
  }
  read_error = close_error = 0;
  for (unsigned poweroff = 0; poweroff < 2; ++poweroff) {
    stop_requested = !poweroff;
    exit_requested = poweroff;
    unsigned before = opens;
    assert(!reload_settings() && opens == before);
  }
  reset_input();
}
static void history_accounting(void) {
  attempt_count = attempt_kept = 0;
  total_uploads = total_transfers = total_written = total_synced = total_acked =
      0;
  memset(&test_ftp, 0, sizeof(test_ftp));
  test_ftp.stopped = true;
  test_ftp.uploads = 2;
  test_ftp.transfers = 3;
  test_ftp.written = 100;
  test_ftp.synced = 90;
  test_ftp.acked = 200;
  unsigned served = 0;
  for (unsigned i = 0; i < RECOVERY_RECORDS * 3 + 1; ++i) {
    attempt_started = i;
    elapsed_ticks = i + 1;
    attempt_served = i % 3 == 0;
    served += attempt_served;
    assert(record_attempt());
    assert(attempt_count == i + 1);
    assert(attempt_kept ==
           (i + 1 < RECOVERY_RECORDS ? i + 1 : RECOVERY_RECORDS));
    for (unsigned j = 0; j < attempt_kept; ++j) {
      unsigned id = i + 1 - attempt_kept + j;
      const Attempt *record = recent_attempt(j);
      assert(record->started == id && record->ended == id + 1);
      assert(record->ftp.uploads == (id % 3 == 0 ? 2 : 0));
    }
    assert(total_uploads == served * 2 && total_transfers == served * 3);
    assert(total_written == served * 100 && total_synced == served * 90);
    assert(total_acked == served * 200);
  }
}
static void saved_credential_handoff(void) {
  const WifiSecurity modes[] = {
      WIFI_SECURITY_WPA2_AES, WIFI_SECURITY_WEP, WIFI_SECURITY_OPEN};
  for (unsigned mode = 0; mode < sizeof(modes) / sizeof(modes[0]); ++mode) {
    reset_input();
    memset(&settings, 0, sizeof(settings));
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
    saved_networks_loaded = false;
    wifi_config = settings.wifi;
    unsigned loads = saved_loads;
    assert(prepare_network_credentials() && saved_loads == loads + 1);
    assert(all_zero(&material, sizeof(material)));
    const RadioScanPlan *plan = network_scan_plan();
    assert(plan->count == 1 &&
           plan->networks[0] == &saved_networks.networks[0].wifi);
    // Native scan observer selects from the persistent owner, not stack data.
    wifi_prepare(&connection, &wifi_config);
    uint8_t beacon[64] = {4, 16, 0x6c, 9, 1};  // BSS, 2412 MHz.
    beacon[6] = 0xd6;
    beacon[7] = 0xff;  // -42 dBm.
    memcpy(beacon + 8, (uint8_t[]){2, 6, 7, 8, 9, 10}, 6);
    beacon[28] = modes[mode] == WIFI_SECURITY_OPEN ? 0 : 16;
    beacon[30] = 0;
    beacon[31] = 3;
    memcpy(beacon + 32, "AP!", 3);
    size_t bytes = 35 + wifi_security_ie(modes[mode], beacon + 35);
    observe_networks(&connection, beacon, bytes);
    assert(saved_networks.selected == 0 && connection.result.selected);
    SavedNetworks cache = saved_networks;
    assert(prepare_selected_credentials(&saved_networks.networks[0]));
    assert(!memcmp(&saved_networks, &cache, sizeof(cache)));
    assert(!memcmp(&settings.ip, &profile->ip, sizeof(settings.ip)));
    assert(wifi_config.security == modes[mode]);
    // Mutation of the borrowed input cannot change the retained material.
    memset(saved_networks.networks[0].pmk, 0, sizeof(profile->pmk));
    memset(saved_networks.networks[0].wep_key, 0, sizeof(profile->wep_key));
    firmftp_config_clear_key(&settings);
    assert(initialize_network_authentication());
    assert(all_zero(&material, sizeof(material)) && connection.ip_seed);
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
    saved_networks = cache;
    saved_networks.failure_order[0] = 1;
    // A rescan keeps cached credentials/failure order and resets selection.
    assert(prepare_network_credentials() && saved_loads == loads + 1);
    assert(saved_networks.selected == saved_networks.count);
    assert(saved_networks.failure_order[0] == 1);
    assert(!memcmp(
        saved_networks.networks, cache.networks, sizeof(cache.networks)));
    // Cancellation during device entropy acquisition erases the copied key.
    test_keys = KEY_START;
    assert(!prepare_selected_credentials(&saved_networks.networks[0]));
    assert(all_zero(&material, sizeof(material)));
    reset_input();
    // Invalid material cannot leave an initialized owner or retained secrets.
    memset(&material, 0xa5, sizeof(material));
    memset(material.nonce, 0, sizeof(material.nonce));
    assert(!initialize_network_authentication());
    assert(!authentication.result.initialized &&
           all_zero(&material, sizeof(material)));
    // Replacing saved selection with explicit INI settings drops the cache.
    assert(reload_settings());
    assert(!saved_networks_loaded &&
           all_zero(&saved_networks, sizeof(saved_networks)));
    plan = network_scan_plan();
    assert(plan->count == 1 && plan->networks[0] == &wifi_config);
    assert(saved_loads == loads + 1);
    wifi_secret_clear(&material, sizeof(material));
  }
}

int main(void) {
  static char scrollback[LOG_SCROLLBACK_MIN];
  event_log_init(&runtime_log, 0, scrollback, sizeof(scrollback));
  reload_ownership();
  input_priority();
  history_accounting();
  saved_credential_handoff();
  puts(
      "Native lifecycle: stop priority, reload ownership, evicted-history "
      "totals and saved credential handoff PASS");
}
