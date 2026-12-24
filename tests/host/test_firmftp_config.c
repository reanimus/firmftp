#include "firmftp_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--parse")) {
    uint8_t data[FF_CONFIG_MAX + 1];
    size_t n = fread(data, 1, sizeof(data), stdin);
    FirmftpConfig c;
    bool ok = firmftp_config(data, n, &c);
    putchar(ok ? 0 : 1);
    if (!ok) {
      for (size_t i = 0; i < sizeof(c); ++i) {
        assert(!((uint8_t *)&c)[i]);
      }
    }
    return 0;
  }
  const char *base =
      "schema=firmftp-v1\nexport_root=sd:/ftp/"
      "\nfirmware_profile=ar6014-nwm-11264\nallow_log_write=1\nssid=Cafe #= "
      "UTF8\nwifi_passphrase= secret = # key "
      "\nmode=ftp\nusername=user\npassword=private-password\nport="
      "2121\npassive_first=50010\npassive_last=50073\nmax_sessions=4\nallow_"
      "writes=1\n";
  FirmftpConfig c;
  ConfigIssue issue;
  const char unknown_line[] = "# comment\r\n\r\nsecret-name=private\n";
  assert(!firmftp_config_diagnose(
      (const uint8_t *)unknown_line, sizeof(unknown_line) - 1, &c, &issue));
  assert(issue.line == 3 && !strcmp(issue.problem, "Unknown setting"));
  const char missing[] = "log_level=info\n";
  assert(!firmftp_config_diagnose(
      (const uint8_t *)missing, sizeof(missing) - 1, &c, &issue));
  assert(!issue.line && strstr(issue.problem, "schema"));
  uint8_t defaults[FF_CONFIG_MAX];
  size_t default_size = settings_default_config(defaults, sizeof(defaults));
  assert(default_size &&
         firmftp_config_diagnose(defaults, default_size, &c, &issue));
  assert(!issue.line && !issue.problem);
  assert(!strcmp(c.ftp.user, "root") && !strcmp(c.ftp.password, "alpine"));
  assert(c.ftp.writes && !c.ftp.unlocked && !c.ftp.always_writable);
  assert(c.ftp.port == 21 && c.ftp.first == 50010 && c.ftp.last == 50073 &&
         c.ftp.sessions == 4 && !c.ftp.direct_uploads && !c.ftp.memory);
  assert(!c.wifi.ssid_length && !c.ip.manual && !c.log_file);
  assert(!strcmp(c.ftp.root, "sd:/") &&
         !strcmp(c.ftp.mdns_hostname, "firmftp"));
  assert(!settings_default_config(defaults, default_size - 1));
  assert(!settings_default_config(NULL, sizeof(defaults)));
  assert(firmftp_config((void *)base, strlen(base), &c));
  assert(c.new3ds_boost == 1);
  // Battery protection defaults on, including for an absent INI.
  assert(c.low_battery_lock == 1 && c.critical_battery_drain == 1);
  for (unsigned drain = 0; drain < 2; ++drain) {
    const char *key = drain ? "critical_battery_drain" : "low_battery_lock";
    char text[1024];
    snprintf(text, sizeof(text), "%s%s=0\n", base, key);
    assert(firmftp_config((void *)text, strlen(text), &c));
    assert(c.low_battery_lock == drain && c.critical_battery_drain == !drain);
    const char *const invalid[] = {"", "2", "01", "on"};
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
      snprintf(text, sizeof(text), "%s%s=%s\n", base, key, invalid[i]);
      assert(!firmftp_config((void *)text, strlen(text), &c));
    }
    snprintf(text, sizeof(text), "%s%s=0\n%s=1\n", base, key, key);
    assert(!firmftp_config((void *)text, strlen(text), &c));
  }
  // On-screen log theme: by name, the first theme when omitted, and never a
  // silent default for an unknown, differently cased or repeated value.
  for (uint32_t theme = 0; theme < SETTINGS_LOG_THEMES; ++theme) {
    char text[1024];
    snprintf(text,
             sizeof(text),
             "%slog_theme=%s\n",
             base,
             settings_log_theme_key(theme));
    assert(firmftp_config((void *)text, strlen(text), &c));
    assert(c.log_theme == theme);
  }
  {
    const char *const invalid[] = {"",
                                   "monokai",
                                   "System",
                                   "nord ",
                                   "0",
                                   "rose-pine-dawn",
                                   "ros\xc3\xa9-pine"};
    char text[1024];
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
      snprintf(text, sizeof(text), "%slog_theme=%s\n", base, invalid[i]);
      assert(!firmftp_config((void *)text, strlen(text), &c));
    }
    snprintf(text, sizeof(text), "%slog_theme=nord\nlog_theme=nord\n", base);
    assert(!firmftp_config((void *)text, strlen(text), &c));
  }
  assert(firmftp_config((void *)base, strlen(base), &c));
  assert(c.log_theme == 0);
  assert(c.brightness == 0.4f && c.screen_timeout_seconds == 300);
  assert(!strcmp(c.nand_keys_path, NWM_KEYS_DEFAULT));
  assert(!strcmp(c.ftp.mdns_hostname, "firmftp"));
  assert(!c.ip.manual && net_ip_config_valid(&c.ip));
  assert(c.ftp.writes && !c.ftp.unlocked && c.wifi.allow_log_write &&
         c.wifi.plaintext_credentials);
  assert(c.passphrase_size == 16 &&
         !memcmp(c.passphrase, " secret = # key ", 16));
  firmftp_config_clear_key(&c);
  for (size_t i = 0; i < sizeof(c.passphrase); ++i) {
    assert(!c.passphrase[i]);
  }
  assert(!c.passphrase_size);
  assert(c.log_level == LOG_INFO && c.log_file &&
         c.log_scrollback_bytes == LOG_SCROLLBACK_DEFAULT);
  assert(c.log_file_max_bytes == LOG_FILE_DEFAULT_BYTES &&
         c.log_keep_files == LOG_FILE_DEFAULT_COUNT);
  char brightness_config[1024];
  snprintf(
      brightness_config, sizeof(brightness_config), "%sbacklight=64\n", base);
  assert(firmftp_config(
             (void *)brightness_config, strlen(brightness_config), &c) &&
         c.legacy_backlight == 64);
  snprintf(brightness_config,
           sizeof(brightness_config),
           "%sbacklight=64\nbrightness=0.25\n",
           base);
  assert(firmftp_config(
             (void *)brightness_config, strlen(brightness_config), &c) &&
         c.brightness == 0.25f && !c.legacy_backlight);
  snprintf(brightness_config,
           sizeof(brightness_config),
           "%sbrightness=0.25\nbacklight=64\n",
           base);
  assert(firmftp_config(
             (void *)brightness_config, strlen(brightness_config), &c) &&
         c.brightness == 0.25f && !c.legacy_backlight);
  SettingsValues preferences = {.brightness = 0.4f,
                                .passive_first = 50010,
                                .passive_last = 50073,
                                .display_level = 1,
                                .file_level = 3,
                                .port = 2222,
                                .mdns_hostname = "bedroom-3ds",
                                .log_file = 0,
                                .log_file_max_bytes = 4096,
                                .log_keep_files = 1,
                                .write_protect = 1,
                                .max_sessions = 4,
                                .scrollback_bytes = 196608};
  uint8_t rewritten[FF_CONFIG_MAX];
  size_t rewritten_size;
  assert(settings_rewrite((const uint8_t *)base,
                          strlen(base),
                          &preferences,
                          rewritten,
                          sizeof(rewritten),
                          &rewritten_size));
  assert(firmftp_config(rewritten, rewritten_size, &c));
  assert(c.ftp.port == 2222 && !strcmp(c.ftp.mdns_hostname, "bedroom-3ds"));
  assert(!c.log_file && c.log_file_max_bytes == 4096 && c.log_keep_files == 1);
  assert(!strcmp(c.ftp.root, "sd:/") && c.ftp.writes && !c.ftp.unlocked);
  assert(!strcmp(c.ftp.password, "private-password") &&
         c.passphrase_size == 16);
  preferences.mdns_hostname[0] = 0;
  preferences.log_file = 1;
  preferences.log_file_max_bytes = LOG_FILE_MAX_BYTES;
  preferences.log_keep_files = LOG_FILE_MAX_COUNT;
  assert(settings_rewrite((const uint8_t *)base,
                          strlen(base),
                          &preferences,
                          rewritten,
                          sizeof(rewritten),
                          &rewritten_size));
  assert(firmftp_config(rewritten, rewritten_size, &c) &&
         !c.ftp.mdns_hostname[0]);
  assert(c.log_file && c.log_file_max_bytes == LOG_FILE_MAX_BYTES &&
         c.log_keep_files == 32);
  char opts[1024];
  char without_root[1024];
  snprintf(without_root,
           sizeof(without_root),
           "schema=firmftp-v1%s",
           strstr(base, "\nfirmware_profile="));
  assert(firmftp_config((void *)without_root, strlen(without_root), &c));
  assert(!strcmp(c.ftp.root, "sd:/") && c.ftp.writes && !c.ftp.unlocked);
  const char *roots[] = {"",
                         "sd:/Missing/",
                         "sd:/Shared files/Nested/",
                         "sd:/",
                         "sd:/../",
                         "nand:/",
                         "sd:/ftp"};
  for (unsigned index = 0; index < sizeof(roots) / sizeof(roots[0]); ++index) {
    snprintf(
        opts, sizeof(opts), "%sexport_root=%s\n", without_root, roots[index]);
    assert(firmftp_config((void *)opts, strlen(opts), &c));
    assert(!strcmp(c.ftp.root, "sd:/"));
    assert(c.ftp.writes && !c.ftp.unlocked);
  }
  snprintf(opts,
           sizeof(opts),
           "%sexport_root=sd:/\nexport_root=sd:/ftp/\n",
           without_root);
  assert(!firmftp_config((void *)opts, strlen(opts), &c));

  snprintf(opts, sizeof(opts), "%swrite_protect=0\n", base);
  assert(firmftp_config((void *)opts, strlen(opts), &c));
  assert(c.ftp.writes && c.ftp.unlocked && c.ftp.always_writable);
  snprintf(opts, sizeof(opts), "%swrite_protect=1\n", base);
  assert(firmftp_config((void *)opts, strlen(opts), &c));
  assert(c.ftp.writes && !c.ftp.unlocked && !c.ftp.always_writable);
  preferences.passive_first = 51000;
  preferences.passive_last = 51031;
  preferences.new3ds_boost = 0;
  preferences.low_battery_lock = 0;
  preferences.critical_battery_drain = 1;
  preferences.screen_timeout_seconds = 120;
  preferences.log_theme = 2;
  preferences.brightness = 0.123456f;
  preferences.write_protect = 0;
  preferences.direct_uploads = 1;
  preferences.max_sessions = 8;
  preferences.scrollback_bytes = 8388608;
  preferences.timezone_offset_minutes = -480;
  assert(settings_rewrite((void *)base,
                          strlen(base),
                          &preferences,
                          rewritten,
                          sizeof(rewritten),
                          &rewritten_size));
  assert(firmftp_config(rewritten, rewritten_size, &c));
  assert(c.new3ds_boost == 0);
  assert(c.low_battery_lock == 0 && c.critical_battery_drain == 1);
  assert(c.screen_timeout_seconds == 120);
  assert(c.log_theme == 2);  // What Save writes, startup reads back.
  assert(c.brightness == preferences.brightness && c.ftp.first == 51000 &&
         c.ftp.last == 51031);
  assert(c.ftp.always_writable && c.ftp.direct_uploads && c.ftp.sessions == 8 &&
         c.ftp.timezone_offset_minutes == -480 &&
         c.log_scrollback_bytes == 8388608);
  snprintf(opts, sizeof(opts), "%smdns_hostname=my-3DS\n", base);
  assert(firmftp_config((void *)opts, strlen(opts), &c));
  assert(!strcmp(c.ftp.mdns_hostname, "my-3DS"));
  snprintf(opts, sizeof(opts), "%smdns_hostname=\n", base);
  assert(firmftp_config((void *)opts, strlen(opts), &c));
  assert(!c.ftp.mdns_hostname[0]);
  snprintf(
      opts, sizeof(opts), "%snand_keys_path=sd:/Private keys/aes.bin\n", base);
  assert(firmftp_config((void *)opts, strlen(opts), &c));
  assert(!strcmp(c.nand_keys_path, "sd:/Private keys/aes.bin"));
  assert(c.ftp.timezone_offset_minutes == 0 && !c.ftp.direct_uploads);
  snprintf(opts, sizeof(opts), "%supload_mode=direct\n", base);
  assert(firmftp_config((void *)opts, strlen(opts), &c) &&
         c.ftp.direct_uploads && !c.ftp.unlocked);
  snprintf(opts, sizeof(opts), "%supload_mode=staged\n", base);
  assert(firmftp_config((void *)opts, strlen(opts), &c) &&
         !c.ftp.direct_uploads);
  snprintf(opts, sizeof(opts), "%stimezone_offset_minutes=-420\n", base);
  assert(firmftp_config((void *)opts, strlen(opts), &c) &&
         c.ftp.timezone_offset_minutes == -420);
  snprintf(opts,
           sizeof(opts),
           "%sip_mode=static\nip_address=192.0.2.42\n"
           "ip_netmask=255.255.255.0\n",
           base);
  assert(firmftp_config((void *)opts, strlen(opts), &c));
  assert(c.ip.manual && !memcmp(c.ip.address, (uint8_t[]){192, 0, 2, 42}, 4) &&
         !memcmp(c.ip.netmask, (uint8_t[]){255, 255, 255, 0}, 4) &&
         !memcmp(c.ip.gateway, (uint8_t[4]){0}, 4));
  strcat(opts, "ip_gateway=192.0.2.1\n");
  assert(firmftp_config((void *)opts, strlen(opts), &c));
  assert(!memcmp(c.ip.gateway, (uint8_t[]){192, 0, 2, 1}, 4));
  const char *levels[] = {"error", "warn", "info", "debug"};
  assert(c.log_display_level == LOG_INFO && c.log_file_level == LOG_INFO);
  for (unsigned i = 0; i < 4; ++i) {
    snprintf(opts, sizeof(opts), "%slog_level=%s\n", base, levels[i]);
    assert(firmftp_config((void *)opts, strlen(opts), &c) &&
           c.log_level == (LogLevel)i && c.log_file);
    assert(c.log_display_level == (LogLevel)i &&
           c.log_file_level == (LogLevel)i);
    for (unsigned j = 0; j < 4; ++j) {
      for (unsigned k = 0; k < 4; ++k) {
        for (unsigned order = 0; order < 2; ++order) {
          const char *format =
              order
                  ? "%slog_display_level=%s\nlog_file_level=%s\nlog_level=%s\n"
                  : "%slog_level=%s\nlog_display_level=%s\nlog_file_level=%s\n";
          snprintf(opts,
                   sizeof(opts),
                   format,
                   base,
                   levels[order ? j : i],
                   levels[order ? k : j],
                   levels[order ? i : k]);
          assert(firmftp_config((void *)opts, strlen(opts), &c));
          assert(c.log_level == (LogLevel)i &&
                 c.log_display_level == (LogLevel)j &&
                 c.log_file_level == (LogLevel)k);
        }
      }
    }
  }
  const char *specific[] = {"log_display_level", "log_file_level"};
  for (unsigned i = 0; i < 2; ++i) {
    snprintf(opts, sizeof(opts), "%s%s=debug\n", base, specific[i]);
    assert(firmftp_config((void *)opts, strlen(opts), &c));
    assert(c.log_display_level == (i ? LOG_INFO : LOG_DEBUG) &&
           c.log_file_level == (i ? LOG_DEBUG : LOG_INFO));
    snprintf(
        opts, sizeof(opts), "%s%s=error\nlog_level=debug\n", base, specific[i]);
    assert(firmftp_config((void *)opts, strlen(opts), &c));
    assert(c.log_display_level == (i ? LOG_DEBUG : LOG_ERROR) &&
           c.log_file_level == (i ? LOG_ERROR : LOG_DEBUG));
    snprintf(opts,
             sizeof(opts),
             "%s%s=debug\n%s=info\n",
             base,
             specific[i],
             specific[i]);
    assert(!firmftp_config((void *)opts, strlen(opts), &c));
    snprintf(opts, sizeof(opts), "%s%s=trace\n", base, specific[i]);
    assert(!firmftp_config((void *)opts, strlen(opts), &c));
  }
  snprintf(opts, sizeof(opts), "%slog_level=trace\n", base);
  assert(!firmftp_config((void *)opts, strlen(opts), &c));
  snprintf(opts, sizeof(opts), "%slog_file=1\n", base);
  assert(!firmftp_config((void *)opts, strlen(opts), &c));
  const char *valid[] = {"1650", "196608", "8388608"};
  for (unsigned i = 0; i < 3; ++i) {
    snprintf(opts, sizeof(opts), "%slog_scrollback_bytes=%s\n", base, valid[i]);
    assert(firmftp_config((void *)opts, strlen(opts), &c));
  }
  const char *invalid[] = {
      "0", "1649", "8388609", "4294968946", "-1", "", " 1650", "1650x"};
  for (unsigned i = 0; i < 8; ++i) {
    snprintf(
        opts, sizeof(opts), "%slog_scrollback_bytes=%s\n", base, invalid[i]);
    assert(!firmftp_config((void *)opts, strlen(opts), &c));
  }
  snprintf(opts,
           sizeof(opts),
           "%slog_scrollback_bytes=1650\nlog_scrollback_bytes=1650\n",
           base);
  assert(!firmftp_config((void *)opts, strlen(opts), &c));
  const char *system =
      "schema=firmftp-v1\nexport_root=sd:/ftp/\n"
      "mode=ftp\nusername=user\npassword=test\nport=2121\n"
      "passive_first=50010\npassive_last=50073\nmax_sessions=4\n"
      "ssid=\nwifi_pmk=invalid\nip_mode=static\nip_address=invalid\n";
  assert(firmftp_config((const uint8_t *)system, strlen(system), &c));
  assert(!c.wifi.ssid_length && !c.ip.manual && !c.raw_pmk &&
         !c.passphrase_size);
  for (size_t i = 0; i < sizeof(c.ip); ++i) {
    assert(!((uint8_t *)&c.ip)[i]);
  }
  for (size_t i = 0; i < sizeof(c.pmk); ++i) {
    assert(!c.pmk[i]);
  }
  uint32_t rng = 42;
  uint8_t data[FF_CONFIG_MAX + 1];
  for (unsigned i = 0; i < 20000; ++i) {
    size_t n = i % sizeof(data);
    for (size_t j = 0; j < n; ++j) {
      rng = rng * 1664525 + 1013904223;
      data[j] = (uint8_t)(rng >> 24);
    }
    bool ok = firmftp_config(data, n, &c);
    if (!ok) {
      for (size_t j = 0; j < sizeof(c); ++j) {
        assert(!((uint8_t *)&c)[j]);
      }
    }
  }
  puts(
      "Unified configuration: literal values, local unlock reset, secret "
      "erasure and 20000 malformed inputs passed");
}
