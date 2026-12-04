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
  assert(firmftp_config((void *)base, strlen(base), &c));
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
    bool valid = index >= 1 && index <= 3;
    assert(firmftp_config((void *)opts, strlen(opts), &c) == valid);
    if (valid) {
      // Parsing preserves even a syntactically valid missing path. The storage
      // owner must reject it rather than inheriting this parser's SD default.
      assert(!strcmp(c.ftp.root, roots[index]));
      assert(c.ftp.writes && !c.ftp.unlocked);
    } else {
      for (size_t byte = 0; byte < sizeof(c); ++byte) {
        assert(!((uint8_t *)&c)[byte]);
      }
    }
  }
  snprintf(opts,
           sizeof(opts),
           "%sexport_root=sd:/\nexport_root=sd:/ftp/\n",
           without_root);
  assert(!firmftp_config((void *)opts, strlen(opts), &c));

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
