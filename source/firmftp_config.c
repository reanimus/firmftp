/* SPDX-License-Identifier: GPL-3.0-only */
#include "firmftp_config.h"
#include <string.h>

static void wipe(void *buffer, size_t bytes) {
  volatile uint8_t *cursor = buffer;
  while (bytes--) {
    *cursor++ = 0;
  }
}

void firmftp_config_clear_key(FirmftpConfig *config) {
  wipe(config->passphrase, sizeof(config->passphrase));
  wipe(config->pmk, sizeof(config->pmk));
  wipe(config->wep_key, sizeof(config->wep_key));
  config->passphrase_size = 0;
}

static int hex(uint8_t digit) {
  if (digit >= '0' && digit <= '9') {
    return digit - '0';
  }
  if (digit >= 'a' && digit <= 'f') {
    return digit - 'a' + 10;
  }
  if (digit >= 'A' && digit <= 'F') {
    return digit - 'A' + 10;
  }
  return -1;
}

static bool append(char *buffer,
                   size_t capacity,
                   const char *line,
                   size_t line_length) {
  size_t used = strlen(buffer);
  if (used + line_length + 1 >= capacity) {
    return false;
  }
  memcpy(buffer + used, line, line_length);
  buffer[used + line_length] = '\n';
  buffer[used + line_length + 1] = 0;
  return true;
}

bool firmftp_config(const uint8_t *data, size_t data_size, FirmftpConfig *out) {
  ConfigIssue ignored;
  return firmftp_config_diagnose(data, data_size, out, &ignored);
}

bool firmftp_config_diagnose(const uint8_t *data,
                             size_t data_size,
                             FirmftpConfig *out,
                             ConfigIssue *issue) {
  if (!issue) {
    return false;
  }
  *issue = (ConfigIssue){.problem = "Empty or oversized file"};
  if (!out) {
    return false;
  }
  memset(out, 0, sizeof(*out));
  if (!data || !data_size || data_size > FF_CONFIG_MAX) {
    return false;
  }
  // Legacy Wi-Fi parser has no storage ownership; its root field stays a
  // compatibility constant. Only the FTP configuration owns the real root.
  FirmftpConfig parsed = {.nand_keys_path = NWM_KEYS_DEFAULT,
                          .log_level = LOG_INFO,
                          .brightness = 0.4f,
                          .screen_timeout_seconds = SCREEN_TIMEOUT_DEFAULT,
                          .new3ds_boost = 1,
                          .low_battery_lock = 1,
                          .critical_battery_drain = 1,
                          .log_scrollback_bytes = LOG_SCROLLBACK_DEFAULT,
                          .log_file_max_bytes = LOG_FILE_DEFAULT_BYTES,
                          .log_keep_files = LOG_FILE_DEFAULT_COUNT};
  char wifi_text[512] =
      "schema=m3-preflight-v1\nwifi_auth=passphrase\nexport_root=sd:/ftp/\n";
  char ftp_text[512] = "schema=m4-v1\n";
  bool root_seen = false;
  bool schema_seen = false;
  bool profile_seen = false;
  bool key_seen = false;
  bool key_valid = true;
  bool wep_key_seen = false;
  bool security_seen = false, security_valid = true;
  bool wep_index_seen = false, wep_auth_seen = false;
  WifiSecurity security = WIFI_SECURITY_WPA2_AES;
  uint8_t wep_size = 0, wep_index = 0;
  bool wep_shared = false, wep_options_valid = true;
  bool ip_valid = true;
  bool valid = false;
  bool timeout_seen = false, boost_seen = false, theme_seen = false;
  bool battery_lock_seen = false, battery_drain_seen = false;
  bool backlight_seen = false, brightness_seen = false;
  bool level_seen = false;
  bool display_level_seen = false;
  bool file_level_seen = false;
  bool file_seen = false;
  bool scroll_seen = false;
  bool max_seen = false;
  bool keep_seen = false;
  bool fat_seen = false, timezone_seen = false;
  char timezone[64] = "";
  bool nand_keys_seen = false;
  bool hostname_seen = false;
  char hostname[64] = "firmftp";
  bool ip_mode_seen = false;
  unsigned ip_fields_seen = 0;
  issue->problem = "Invalid or duplicate setting";
  for (size_t position = 0; position < data_size;) {
    ++issue->line;
    size_t end = position;
    while (end < data_size && data[end] != '\n') {
      ++end;
    }
    size_t line_length = end - position;
    if (line_length && data[position + line_length - 1] == '\r') {
      --line_length;
    }
    const char *line = (const char *)data + position;
    position = end < data_size ? end + 1 : end;
    if (line_length > 127) {
      issue->problem = "Line exceeds 127 bytes";
      goto done;
    }
    for (size_t i = 0; i < line_length; ++i) {
      if ((uint8_t)line[i] < 32 || (uint8_t)line[i] == 127) {
        goto done;
      }
    }
    if (!line_length || line[0] == '#') {
      continue;
    }
    const char *separator = memchr(line, '=', line_length);
    if (!separator) {
      issue->problem = "Expected name=value";
      goto done;
    }
    size_t key_length = (size_t)(separator - line),
           value_length = line_length - key_length - 1;
    const uint8_t *value_bytes = (const uint8_t *)separator + 1;
#define IS(s) (key_length == sizeof(s) - 1 && !memcmp(line, s, key_length))
    if (IS("schema")) {
      if (schema_seen || value_length != 10 ||
          memcmp(value_bytes, "firmftp-v1", 10)) {
        goto done;
      }
      schema_seen = true;
    } else if (IS("wifi_security")) {
      if (security_seen) {
        goto done;
      }
      security_seen = true;
      static const char *const names[] = {
          "wpa2-aes", "wpa-tkip", "wpa-aes", "wpa2-tkip", "wep"};
      security_valid = false;
      // Open networks are accepted only through explicitly saved system
      // profiles.
      for (unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        if (value_length == strlen(names[i]) &&
            !memcmp(value_bytes, names[i], value_length)) {
          security = (WifiSecurity)i;
          security_valid = true;
        }
      }
    } else if (IS("wifi_wep_key_index")) {
      if (wep_index_seen) {
        goto done;
      }
      wep_index_seen = true;
      wep_options_valid &=
          value_length == 1 && value_bytes[0] >= '0' && value_bytes[0] <= '3';
      if (wep_options_valid) {
        wep_index = value_bytes[0] - '0';
      }
    } else if (IS("wifi_wep_auth")) {
      if (wep_auth_seen) {
        goto done;
      }
      wep_auth_seen = true;
      wep_shared = value_length == 6 && !memcmp(value_bytes, "shared", 6);
      wep_options_valid &=
          wep_shared || (value_length == 4 && !memcmp(value_bytes, "open", 4));
    } else if (IS("wifi_passphrase") || IS("wifi_pmk") ||
               IS("wifi_wep_key_hex")) {
      if (key_seen) {
        goto done;
      }
      key_seen = true;
      if (IS("wifi_wep_key_hex")) {
        wep_key_seen = true;
        key_valid =
            value_length == 10 || value_length == 26 || value_length == 32;
        if (key_valid) {
          wep_size = (uint8_t)(value_length / 2);
        }
        for (unsigned i = 0; key_valid && i < wep_size; ++i) {
          int high = hex(value_bytes[i * 2]), low = hex(value_bytes[i * 2 + 1]);
          key_valid = high >= 0 && low >= 0;
          if (key_valid) {
            parsed.wep_key[i] = (uint8_t)(high * 16 + low);
          }
        }
      } else if (IS("wifi_passphrase")) {
        key_valid = value_length >= 8 && value_length <= 63;
        for (size_t i = 0; i < value_length; ++i) {
          key_valid &= value_bytes[i] <= 126;
        }
        if (key_valid) {
          memcpy(parsed.passphrase, value_bytes, value_length);
          parsed.passphrase_size = value_length;
        }
      } else {
        parsed.raw_pmk = true;
        key_valid = value_length == 64;
        for (unsigned i = 0; key_valid && i < 32; ++i) {
          int high = hex(value_bytes[i * 2]), low = hex(value_bytes[i * 2 + 1]);
          key_valid = high >= 0 && low >= 0;
          if (key_valid) {
            parsed.pmk[i] = (uint8_t)(high * 16 + low);
          }
        }
      }
    } else if (IS("ip_mode")) {
      if (ip_mode_seen) {
        goto done;
      }
      ip_mode_seen = true;
      if (value_length == 4 && !memcmp(value_bytes, "dhcp", 4)) {
        parsed.ip.manual = false;
      } else if (value_length == 6 && !memcmp(value_bytes, "static", 6)) {
        parsed.ip.manual = true;
      } else {
        ip_valid = false;
      }
    } else if (IS("ip_address") || IS("ip_netmask") || IS("ip_gateway")) {
      unsigned field = IS("ip_address") ? 1u : IS("ip_netmask") ? 2u : 4u;
      uint8_t *address = field == 1   ? parsed.ip.address
                         : field == 2 ? parsed.ip.netmask
                                      : parsed.ip.gateway;
      if (ip_fields_seen & field) {
        goto done;
      }
      ip_valid &= net_ip_parse_address(value_bytes, value_length, address);
      ip_fields_seen |= field;
    } else if (IS("mdns_hostname")) {
      if (hostname_seen || value_length >= sizeof(hostname)) {
        goto done;
      }
      hostname_seen = true;
      memcpy(hostname, value_bytes, value_length);
      hostname[value_length] = 0;
      if (value_length && !ftp_hostname(hostname)) {
        goto done;
      }
    } else if (IS("nand_keys_path")) {
      if (nand_keys_seen ||
          !nwm_key_path_valid((const char *)value_bytes, value_length)) {
        goto done;
      }
      nand_keys_seen = true;
      memcpy(parsed.nand_keys_path, value_bytes, value_length);
      parsed.nand_keys_path[value_length] = 0;
    } else if (IS("timezone")) {
      if (timezone_seen || value_length >= sizeof(timezone)) {
        goto done;
      }
      timezone_seen = true;
      memcpy(timezone, value_bytes, value_length);
      timezone[value_length] = 0;
      if (!timezone_name_valid(timezone)) {
        goto done;
      }
    } else if (IS("timezone_offset_minutes")) {
      bool *seen = &fat_seen;
      if (*seen || !value_length) {
        goto done;
      }
      *seen = true;
      bool minus = value_bytes[0] == '-';
      size_t i = minus ? 1 : 0;
      int64_t value = 0, limit = 840;
      if (i == value_length) {
        goto done;
      }
      for (; i < value_length; ++i) {
        if (value_bytes[i] < '0' || value_bytes[i] > '9' ||
            value > (limit - (value_bytes[i] - '0')) / 10) {
          goto done;
        }
        value = value * 10 + value_bytes[i] - '0';
      }
      if (minus) {
        value = -value;
      }
      parsed.ftp.timezone_offset_minutes = (int)value;
    } else if (IS("export_root")) {
      if (root_seen) {
        goto done;
      }
      root_seen = true;
      // Obsolete setting: all current payloads share the whole SD card.
    } else if (IS("log_scrollback_bytes")) {
      if (scroll_seen || !value_length) {
        goto done;
      }
      scroll_seen = true;
      size_t value = 0;
      for (size_t i = 0; i < value_length; ++i) {
        if (value_bytes[i] < '0' || value_bytes[i] > '9' ||
            value > (LOG_SCROLLBACK_MAX - (value_bytes[i] - '0')) / 10) {
          goto done;
        }
        value = value * 10 + value_bytes[i] - '0';
      }
      if (value < LOG_SCROLLBACK_MIN || value > LOG_SCROLLBACK_MAX) {
        goto done;
      }
      parsed.log_scrollback_bytes = value;
    } else if (IS("log_file_max_bytes") || IS("log_keep_files")) {
      bool maximum = IS("log_file_max_bytes");
      bool *seen = maximum ? &max_seen : &keep_seen;
      size_t value = 0,
             limit = maximum ? LOG_FILE_MAX_BYTES : LOG_FILE_MAX_COUNT;
      if (*seen || !value_length) {
        goto done;
      }
      *seen = true;
      for (size_t i = 0; i < value_length; ++i) {
        if (value_bytes[i] < '0' || value_bytes[i] > '9' ||
            value > (limit - (value_bytes[i] - '0')) / 10) {
          goto done;
        }
        value = value * 10 + value_bytes[i] - '0';
      }
      if (value < (maximum ? LOG_FILE_MIN_BYTES : 1) || value > limit) {
        goto done;
      }
      if (maximum) {
        parsed.log_file_max_bytes = value;
      } else {
        parsed.log_keep_files = (unsigned)value;
      }
    } else if (IS("new3ds_boost")) {
      if (boost_seen || value_length != 1 ||
          (value_bytes[0] != '0' && value_bytes[0] != '1')) {
        goto done;
      }
      boost_seen = true;
      parsed.new3ds_boost = value_bytes[0] - '0';
    } else if (IS("log_theme")) {
      // A theme is stored by name; an unknown name is an error, not a default.
      if (theme_seen ||
          !settings_log_theme_parse(
              (const char *)value_bytes, value_length, &parsed.log_theme)) {
        goto done;
      }
      theme_seen = true;
    } else if (IS("low_battery_lock") || IS("critical_battery_drain")) {
      bool drain = IS("critical_battery_drain");
      bool *seen = drain ? &battery_drain_seen : &battery_lock_seen;
      if (*seen || value_length != 1 ||
          (value_bytes[0] != '0' && value_bytes[0] != '1')) {
        goto done;
      }
      *seen = true;
      if (drain) {
        parsed.critical_battery_drain = value_bytes[0] - '0';
      } else {
        parsed.low_battery_lock = value_bytes[0] - '0';
      }
    } else if (IS("screen_timeout_seconds")) {
      char seconds[4] = {0};
      if (timeout_seen || !value_length || value_length >= sizeof(seconds)) {
        goto done;
      }
      memcpy(seconds, value_bytes, value_length);
      if (!settings_number(seconds, 0, 600, &parsed.screen_timeout_seconds) ||
          !settings_timeout_valid(parsed.screen_timeout_seconds)) {
        goto done;
      }
      timeout_seen = true;
    } else if (IS("brightness")) {
      if (brightness_seen ||
          !settings_brightness_parse(
              (const char *)value_bytes, value_length, &parsed.brightness)) {
        goto done;
      }
      brightness_seen = true;
    } else if (IS("backlight")) {
      if (backlight_seen || !value_length || value_length > 3) {
        goto done;
      }
      backlight_seen = true;
      unsigned luminance = 0;
      for (size_t i = 0; i < value_length; ++i) {
        if (value_bytes[i] < '0' || value_bytes[i] > '9') {
          goto done;
        }
        luminance = luminance * 10 + value_bytes[i] - '0';
      }
      if (luminance < 16 || luminance > 142) {
        goto done;
      }
      parsed.legacy_backlight = luminance;
    } else if (IS("log_level") || IS("log_display_level") ||
               IS("log_file_level")) {
      bool *seen = IS("log_level")           ? &level_seen
                   : IS("log_display_level") ? &display_level_seen
                                             : &file_level_seen;
      LogLevel *level = IS("log_level")           ? &parsed.log_level
                        : IS("log_display_level") ? &parsed.log_display_level
                                                  : &parsed.log_file_level;
      if (*seen) {
        goto done;
      }
      *seen = true;
      if (value_length == 5 && !memcmp(value_bytes, "error", 5)) {
        *level = LOG_ERROR;
      } else if (value_length == 4 && !memcmp(value_bytes, "warn", 4)) {
        *level = LOG_WARN;
      } else if (value_length == 4 && !memcmp(value_bytes, "info", 4)) {
        *level = LOG_INFO;
      } else if (value_length == 5 && !memcmp(value_bytes, "debug", 5)) {
        *level = LOG_DEBUG;
      } else {
        goto done;
      }
    } else if (IS("log_file") || IS("allow_log_write")) {
      if (file_seen || value_length != 1 ||
          (value_bytes[0] != '0' && value_bytes[0] != '1')) {
        goto done;
      }
      file_seen = true;
      parsed.log_file = value_bytes[0] == '1';
    } else if (IS("ssid") || IS("scan_ssid_hex") || IS("firmware_profile")) {
      profile_seen |= IS("firmware_profile");
      if (!append(wifi_text, sizeof(wifi_text), line, line_length)) {
        goto done;
      }
    } else if (IS("mode") || IS("username") || IS("password") || IS("port") ||
               IS("passive_first") || IS("passive_last") ||
               IS("max_sessions") || IS("allow_writes") ||
               IS("write_protect") || IS("upload_mode")) {
      if (!append(ftp_text, sizeof(ftp_text), line, line_length)) {
        goto done;
      }
    } else {
      issue->problem = "Unknown setting";
      goto done;
    }
#undef IS
  }
  // Downstream parsers check several related options together.
  issue->line = 0;
  issue->problem = "Too many settings";
  static const char default_profile[] = "firmware_profile=ar6014-nwm-11264";
  if (!profile_seen && !append(wifi_text,
                               sizeof(wifi_text),
                               default_profile,
                               sizeof(default_profile) - 1)) {
    goto done;
  }
  // Keep the legacy adapter schema internal; callers cannot select a subtree.
  static const char default_root[] = "export_root=sd:/";
  if (!append(
          ftp_text, sizeof(ftp_text), default_root, sizeof(default_root) - 1)) {
    goto done;
  }
  if (brightness_seen) {
    parsed.legacy_backlight = 0;
  }
  int fat_offset = parsed.ftp.timezone_offset_minutes;
  if (!schema_seen) {
    issue->problem = "Missing schema=firmftp-v1";
    goto done;
  }
  if (wifi_parse_optional_config(wifi_text, strlen(wifi_text), &parsed.wifi)) {
    issue->problem = "Check SSID and firmware profile";
    goto done;
  }
  if (!ftp_config((const uint8_t *)ftp_text, strlen(ftp_text), &parsed.ftp)) {
    issue->problem = "Check FTP login, ports and options";
    goto done;
  }
  if (parsed.wifi.ssid_length) {
    if (!security_valid || !wep_options_valid ||
        (security == WIFI_SECURITY_WEP
             ? !wep_key_seen
             : (wep_key_seen || wep_index_seen || wep_auth_seen)) ||
        !key_seen || !key_valid) {
      issue->problem = "Check Wi-Fi security and key";
      goto done;
    }
    if (!ip_valid ||
        (parsed.ip.manual ? (ip_fields_seen & 3u) != 3u
                          : ip_fields_seen != 0) ||
        !net_ip_config_valid(&parsed.ip)) {
      issue->problem = "Check IP settings for this SSID";
      goto done;
    }
    parsed.wifi.security = security;
    parsed.wifi.wep_key_size = wep_size;
    parsed.wifi.wep_key_index = wep_index;
    parsed.wifi.wep_shared_auth = wep_shared;
  } else {
    // Credentials and addressing belong to their SSID. Never mix leftover
    // INI fields with a system-saved network, regardless of setting order.
    firmftp_config_clear_key(&parsed);
    parsed.raw_pmk = false;
    memset(&parsed.ip, 0, sizeof(parsed.ip));
  }
  parsed.ftp.timezone_offset_minutes = fat_offset;
  memcpy(parsed.ftp.timezone, timezone, sizeof(timezone));
  memcpy(parsed.ftp.mdns_hostname, hostname, sizeof(hostname));
  if (!display_level_seen) {
    parsed.log_display_level = parsed.log_level;
  }
  if (!file_level_seen) {
    parsed.log_file_level = parsed.log_level;
  }
  parsed.wifi.allow_log_write = parsed.log_file;
  parsed.wifi.plaintext_credentials = !parsed.raw_pmk;
  *out = parsed;
  *issue = (ConfigIssue){0};
  valid = true;
done:
  wipe(&parsed, sizeof(parsed));
  wipe(wifi_text, sizeof(wifi_text));
  wipe(ftp_text, sizeof(ftp_text));
  return valid;
}
