/* SPDX-License-Identifier: GPL-3.0-only */
#include "settings.h"
#include "event_log.h"
#include "hostname.h"
#include "timezone.h"
#include <stdio.h>
#include <string.h>

size_t settings_default_config(uint8_t *output, size_t capacity) {
  // Non-secret public defaults. Optional preferences retain parser defaults;
  // saved NAND profiles own Wi-Fi credentials and paired IPv4 configuration.
  static const char defaults[] =
      "schema=firmftp-v1\nmode=ftp\nusername=root\npassword=alpine\n"
      "port=21\npassive_first=50010\npassive_last=50073\n"
      "max_sessions=4\nwrite_protect=1\nupload_mode=staged\n";
  size_t size = sizeof(defaults) - 1;
  if (!output || capacity < size) {
    return 0;
  }
  memcpy(output, defaults, size);
  return size;
}

void settings_erase(void *buffer, size_t size) {
  volatile uint8_t *bytes = buffer;
  while (size--) {
    *bytes++ = 0;
  }
}
static bool field_valid(const char *text,
                        size_t capacity,
                        bool selected,
                        bool username) {
  const char *end = memchr(text, 0, capacity);
  if (!end || (selected && end == text)) {
    return false;
  }
  for (size_t i = 0; i < capacity; ++i) {
    if (text + i >= end || !selected) {
      if (text[i]) {
        return false;
      }
    } else if ((unsigned char)text[i] < 32 || (unsigned char)text[i] > 126 ||
               (username && text[i] == ':')) {
      return false;
    }
  }
  return true;
}
bool settings_login_valid(const SettingsLogin *login) {
  if (!login || (login->fields & ~(SETTINGS_USERNAME | SETTINGS_PASSWORD)) ||
      !field_valid(login->username,
                   sizeof(login->username),
                   login->fields & SETTINGS_USERNAME,
                   true) ||
      !field_valid(login->password,
                   sizeof(login->password),
                   login->fields & SETTINGS_PASSWORD,
                   false)) {
    return false;
  }
  for (size_t i = 0; i < sizeof(login->reserved); ++i) {
    if (login->reserved[i]) {
      return false;
    }
  }
  return true;
}

static const uint32_t screen_timeouts[] = {0, 30, 60, 120, 300, 600};
enum {
  kTimeoutCount = sizeof(screen_timeouts) / sizeof(screen_timeouts[0])
};

bool settings_timeout_valid(uint32_t seconds) {
  for (unsigned i = 0; i < kTimeoutCount; ++i) {
    if (screen_timeouts[i] == seconds) {
      return true;
    }
  }
  return false;
}

uint32_t settings_timeout_next(uint32_t seconds) {
  for (unsigned i = 0; i < kTimeoutCount; ++i) {
    if (screen_timeouts[i] == seconds) {
      return screen_timeouts[(i + 1) % kTimeoutCount];
    }
  }
  return SCREEN_TIMEOUT_DEFAULT;
}

static const char *const log_theme_keys[SETTINGS_LOG_THEMES] = {
    "system",
    "solarized-light",
    "solarized-dark",
    "gruvbox-dark",
    "dracula",
    "nord",
    "catppuccin-mocha",
    "tokyo-night",
    "atom-one-dark",
    "rose-pine",
};

const char *settings_log_theme_key(uint32_t theme) {
  return theme < SETTINGS_LOG_THEMES ? log_theme_keys[theme] : NULL;
}

bool settings_log_theme_parse(const char *text,
                              size_t length,
                              uint32_t *theme) {
  for (uint32_t index = 0; text && theme && index < SETTINGS_LOG_THEMES;
       ++index) {
    if (strlen(log_theme_keys[index]) == length &&
        !memcmp(text, log_theme_keys[index], length)) {
      *theme = index;
      return true;
    }
  }
  return false;
}

uint32_t settings_log_theme_next(uint32_t theme) {
  return theme + 1 < SETTINGS_LOG_THEMES ? theme + 1 : 0;
}

bool settings_values_valid(const SettingsValues *values) {
  if (!values || !(values->brightness >= 0.0f && values->brightness <= 1.0f) ||
      values->display_level > 3 || values->file_level > 3 || values->port < 1 ||
      values->port > 65535 || values->passive_first < 1 ||
      values->passive_first > 65535 || values->passive_last < 1 ||
      values->passive_last > 65535 || values->log_file > 1 ||
      values->log_file_max_bytes < LOG_FILE_MIN_BYTES ||
      values->log_file_max_bytes > LOG_FILE_MAX_BYTES ||
      !values->log_keep_files || values->log_keep_files > LOG_FILE_MAX_COUNT ||
      values->write_protect > 1 || values->direct_uploads > 1 ||
      !values->max_sessions || values->max_sessions > 32 ||
      values->scrollback_bytes < LOG_SCROLLBACK_MIN ||
      values->scrollback_bytes > LOG_SCROLLBACK_MAX ||
      values->timezone_offset_minutes < -840 ||
      values->timezone_offset_minutes > 840 ||
      !memchr(values->timezone, 0, sizeof(values->timezone)) ||
      !timezone_name_valid(values->timezone) ||
      !memchr(values->mdns_hostname, 0, sizeof(values->mdns_hostname)) ||
      (values->mdns_hostname[0] && !hostname_valid(values->mdns_hostname))) {
    return false;
  }
  for (size_t i = 0; i < sizeof(values->reserved) / sizeof(values->reserved[0]);
       ++i) {
    if (values->reserved[i]) {
      return false;
    }
  }
  return values->new3ds_boost <= 1 && values->low_battery_lock <= 1 &&
         values->critical_battery_drain <= 1 &&
         values->log_theme < SETTINGS_LOG_THEMES &&
         settings_timeout_valid(values->screen_timeout_seconds);
}

bool settings_ports_valid(const SettingsValues *values) {
  return values && values->port >= 1 && values->port <= 65535 &&
         values->passive_first >= 1 && values->passive_last <= 65535 &&
         values->passive_last >= values->passive_first &&
         values->passive_last - values->passive_first < 256 &&
         values->max_sessions >= 1 && values->max_sessions <= 32 &&
         values->max_sessions <=
             values->passive_last - values->passive_first + 1 &&
         (values->port < values->passive_first ||
          values->port > values->passive_last);
}
bool settings_brightness_parse(const char *text, size_t length, float *value) {
  if (!text || !value || !length || length > 8 ||
      (text[0] != '0' && text[0] != '1')) {
    return false;
  }
  uint32_t numerator = text[0] - '0', denominator = 1;
  if (length > 1) {
    if (length < 3 || text[1] != '.') {
      return false;
    }
    for (size_t i = 2; i < length; ++i) {
      if (text[i] < '0' || text[i] > '9') {
        return false;
      }
      numerator = numerator * 10 + text[i] - '0';
      denominator *= 10;
    }
  }
  if (numerator > denominator) {
    return false;
  }
  *value = (float)numerator / denominator;
  return true;
}

bool settings_number(const char *text,
                     uint32_t minimum,
                     uint32_t maximum,
                     uint32_t *value) {
  if (!text || !*text || !value) {
    return false;
  }
  uint32_t parsed = 0;
  for (const char *digit = text; *digit; ++digit) {
    if (*digit < '0' || *digit > '9' || (uint32_t)(*digit - '0') > maximum ||
        parsed > (maximum - (uint32_t)(*digit - '0')) / 10) {
      return false;
    }
    parsed = parsed * 10 + (uint32_t)(*digit - '0');
  }
  if (parsed < minimum) {
    return false;
  }
  *value = parsed;
  return true;
}
bool settings_ftp_restart_required(const SettingsValues *values,
                                   const SettingsValues *active) {
  return values->passive_first != active->passive_first ||
         values->passive_last != active->passive_last ||
         values->max_sessions != active->max_sessions ||
         values->port != active->port ||
         strcmp(values->mdns_hostname, active->mdns_hostname);
}
bool settings_apply_on_save(const SettingsValues *values,
                            const SettingsValues *boot) {
  return values->new3ds_boost != boot->new3ds_boost ||
         values->low_battery_lock != boot->low_battery_lock ||
         values->critical_battery_drain != boot->critical_battery_drain ||
         values->scrollback_bytes != boot->scrollback_bytes ||
         (!values->timezone[0] && !boot->timezone[0] &&
          values->timezone_offset_minutes != boot->timezone_offset_minutes) ||
         strcmp(values->timezone, boot->timezone) ||
         values->log_file != boot->log_file ||
         values->log_file_max_bytes != boot->log_file_max_bytes ||
         values->log_keep_files != boot->log_keep_files;
}

// Keep these indices aligned with the serialized replacement keys below.
enum {
  kPreferenceKeys = 21,
  kUsernameKey = kPreferenceKeys,
  kPasswordKey,
  kSettingKeys
};
static bool selected_key(unsigned index, const SettingsLogin *login) {
  return index < kPreferenceKeys ||
         (login &&
          (login->fields &
           (index == kUsernameKey ? SETTINGS_USERNAME : SETTINGS_PASSWORD)));
}

static bool append(uint8_t *output,
                   size_t capacity,
                   size_t *used,
                   const void *data,
                   size_t bytes) {
  if (bytes > capacity - *used) {
    return false;
  }
  memcpy(output + *used, data, bytes);
  *used += bytes;
  return true;
}

static bool append_replacement(uint8_t *output,
                               size_t capacity,
                               size_t *used,
                               unsigned index,
                               char replacements[kPreferenceKeys][88],
                               const SettingsLogin *login) {
  if (index < kPreferenceKeys) {
    return append(output,
                  capacity,
                  used,
                  replacements[index],
                  strlen(replacements[index]));
  }
  const char *key = index == kUsernameKey ? "username=" : "password=";
  const char *value = index == kUsernameKey ? login->username : login->password;
  return append(output, capacity, used, key, strlen(key)) &&
         append(output, capacity, used, value, strlen(value)) &&
         append(output, capacity, used, "\n", 1);
}

bool settings_rewrite_login(const uint8_t *input,
                            size_t size,
                            const SettingsValues *values,
                            const SettingsLogin *login,
                            uint8_t *output,
                            size_t capacity,
                            size_t *written) {
  if (written) {
    *written = 0;
  }
  if (!input || !output || !written || !size || size > SETTINGS_CONFIG_MAX ||
      !settings_values_valid(values) || !settings_ports_valid(values) ||
      (login && !settings_login_valid(login))) {
    return false;
  }
  if (capacity > SETTINGS_CONFIG_MAX) {
    capacity = SETTINGS_CONFIG_MAX;
  }
  static const char *const keys[] = {"brightness",
                                     "log_display_level",
                                     "log_file_level",
                                     "mdns_hostname",
                                     "port",
                                     "log_file",
                                     "log_file_max_bytes",
                                     "log_keep_files",
                                     "write_protect",
                                     "upload_mode",
                                     "max_sessions",
                                     "timezone_offset_minutes",
                                     "log_scrollback_bytes",
                                     "passive_first",
                                     "passive_last",
                                     "timezone",
                                     "screen_timeout_seconds",
                                     "new3ds_boost",
                                     "low_battery_lock",
                                     "critical_battery_drain",
                                     "log_theme",
                                     "username",
                                     "password"};
  static const char *const levels[] = {"error", "warn", "info", "debug"};
  char replacements[kPreferenceKeys][88];
  // Fixed decimal avoids newlib's optional float printf and locale dependence.
  uint32_t millionths = (uint32_t)(values->brightness * 1000000.0f + 0.5f);
  snprintf(replacements[0],
           sizeof(replacements[0]),
           "brightness=%lu.%06lu\n",
           (unsigned long)(millionths / 1000000),
           (unsigned long)(millionths % 1000000));
  snprintf(replacements[1],
           sizeof(replacements[1]),
           "log_display_level=%s\n",
           levels[values->display_level]);
  snprintf(replacements[2],
           sizeof(replacements[2]),
           "log_file_level=%s\n",
           levels[values->file_level]);
  snprintf(replacements[3],
           sizeof(replacements[3]),
           "mdns_hostname=%s\n",
           values->mdns_hostname);
  snprintf(replacements[4],
           sizeof(replacements[4]),
           "port=%lu\n",
           (unsigned long)values->port);
  snprintf(replacements[5],
           sizeof(replacements[5]),
           "log_file=%lu\n",
           (unsigned long)values->log_file);
  snprintf(replacements[6],
           sizeof(replacements[6]),
           "log_file_max_bytes=%lu\n",
           (unsigned long)values->log_file_max_bytes);
  snprintf(replacements[7],
           sizeof(replacements[7]),
           "log_keep_files=%lu\n",
           (unsigned long)values->log_keep_files);
  snprintf(replacements[8],
           sizeof(replacements[8]),
           "write_protect=%lu\n",
           (unsigned long)values->write_protect);
  snprintf(replacements[9],
           sizeof(replacements[9]),
           "upload_mode=%s\n",
           values->direct_uploads ? "direct" : "staged");
  snprintf(replacements[10],
           sizeof(replacements[10]),
           "max_sessions=%lu\n",
           (unsigned long)values->max_sessions);
  snprintf(replacements[11],
           sizeof(replacements[11]),
           "timezone_offset_minutes=%ld\n",
           (long)values->timezone_offset_minutes);
  // A named zone owns all UTC/local conversions. Remove an old offset line,
  // and do not append a new one; keep the fallback only for legacy-only INIs.
  if (values->timezone[0]) {
    replacements[11][0] = 0;
  }
  snprintf(replacements[12],
           sizeof(replacements[12]),
           "log_scrollback_bytes=%lu\n",
           (unsigned long)values->scrollback_bytes);
  snprintf(replacements[13],
           sizeof(replacements[13]),
           "passive_first=%lu\n",
           (unsigned long)values->passive_first);
  snprintf(replacements[14],
           sizeof(replacements[14]),
           "passive_last=%lu\n",
           (unsigned long)values->passive_last);
  snprintf(replacements[15],
           sizeof(replacements[15]),
           "timezone=%s\n",
           values->timezone);
  snprintf(replacements[16],
           sizeof(replacements[16]),
           "screen_timeout_seconds=%lu\n",
           (unsigned long)values->screen_timeout_seconds);
  snprintf(replacements[17],
           sizeof(replacements[17]),
           "new3ds_boost=%lu\n",
           (unsigned long)values->new3ds_boost);
  snprintf(replacements[18],
           sizeof(replacements[18]),
           "low_battery_lock=%lu\n",
           (unsigned long)values->low_battery_lock);
  snprintf(replacements[19],
           sizeof(replacements[19]),
           "critical_battery_drain=%lu\n",
           (unsigned long)values->critical_battery_drain);
  snprintf(replacements[20],
           sizeof(replacements[20]),
           "log_theme=%s\n",
           log_theme_keys[values->log_theme]);
  bool seen[kSettingKeys] = {false}, schema = false;
  size_t used = 0;
  for (size_t start = 0; start < size;) {
    size_t end = start;
    while (end < size && input[end] != '\n') {
      ++end;
    }
    size_t length = end - start;
    if (length && input[start + length - 1] == '\r') {
      --length;
    }
    if (length > 127) {
      return false;
    }
    for (size_t i = 0; i < length; ++i) {
      if (input[start + i] < 32 || input[start + i] == 127) {
        return false;
      }
    }
    size_t next = end < size ? end + 1 : end;
    const uint8_t *line = input + start;
    const uint8_t *equals = memchr(line, '=', length);
    if (length && line[0] != '#' && !equals) {
      return false;
    }
    if (length >= 7 && !memcmp(line, "schema=", 7)) {
      if (schema || length != 17 || memcmp(line + 7, "firmftp-v1", 10)) {
        return false;
      }
      schema = true;
    }
    // Migrate the old luminance setting to the normalized preference.
    if (equals && (size_t)(equals - line) == 9 &&
        !memcmp(line, "backlight", 9)) {
      start = next;
      continue;
    }
    // A GUI save migrates the legacy authorization gate to the explicit
    // write-protection policy, never leaving two conflicting settings behind.
    if (equals && (size_t)(equals - line) == 12 &&
        !memcmp(line, "allow_writes", 12)) {
      start = next;
      continue;
    }
    // The server always shares the SD card; discard the obsolete option.
    if (equals && (size_t)(equals - line) == 11 &&
        !memcmp(line, "export_root", 11)) {
      start = next;
      continue;
    }
    unsigned target = kSettingKeys;
    for (unsigned i = 0; i < kSettingKeys; ++i) {
      if (selected_key(i, login) && equals &&
          (size_t)(equals - line) == strlen(keys[i]) &&
          !memcmp(line, keys[i], strlen(keys[i]))) {
        target = i;
      }
    }
    // Canonicalize the legacy enable alias rather than emitting both names.
    if (equals && (size_t)(equals - line) == 15 &&
        !memcmp(line, "allow_log_write", 15)) {
      target = 5;
    }
    if (target < kSettingKeys) {
      if (seen[target] ||
          !append_replacement(
              output, capacity, &used, target, replacements, login)) {
        return false;
      }
      seen[target] = true;
    } else if (!append(output, capacity, &used, line, next - start)) {
      return false;
    }
    start = next;
  }
  if (!schema) {
    return false;
  }
  if (used && output[used - 1] != '\n' &&
      !append(output, capacity, &used, "\n", 1)) {
    return false;
  }
  for (unsigned i = 0; i < kSettingKeys; ++i) {
    if (selected_key(i, login) && !seen[i] &&
        !append_replacement(output, capacity, &used, i, replacements, login)) {
      return false;
    }
  }
  *written = used;
  return true;
}

bool settings_rewrite(const uint8_t *input,
                      size_t size,
                      const SettingsValues *values,
                      uint8_t *output,
                      size_t capacity,
                      size_t *written) {
  return settings_rewrite_login(
      input, size, values, NULL, output, capacity, written);
}

bool settings_size_parse(const char *text, unsigned unit, uint32_t *bytes) {
  if (!text || !bytes || unit > 2) {
    return false;
  }
  size_t length = strlen(text);
  if (!length || length > 30) {
    return false;
  }
  uint32_t scale = 1u << (unit * 10);
  uint64_t whole = 0;
  size_t point = length;
  for (size_t i = 0; i < length; ++i) {
    if (text[i] == '.' && point == length && i && i + 1 < length) {
      point = i;
    } else if (text[i] < '0' || text[i] > '9') {
      return false;
    } else if (point == length) {
      whole = whole * 10 + text[i] - '0';
      if (whole > UINT32_MAX / scale) {
        return false;
      }
    }
  }
  uint32_t fraction = 0;
  if (point < length) {
    for (size_t i = length; i > point + 1; --i) {
      fraction = (fraction + (text[i - 1] - '0') * scale) / 10;
    }
  }
  uint64_t total = whole * scale + fraction;
  if (total > UINT32_MAX) {
    return false;
  }
  *bytes = (uint32_t)total;
  return true;
}
void settings_size_text(uint32_t bytes, unsigned unit, char output[32]) {
  if (unit > 2) {
    output[0] = 0;
    return;
  }
  uint32_t scale = 1u << (unit * 10);
  size_t used =
      (size_t)snprintf(output, 32, "%lu", (unsigned long)(bytes / scale));
  uint32_t remainder = bytes % scale;
  if (remainder) {
    output[used++] = '.';
  }
  // A power-of-two denominator terminates after at most twenty digits.
  while (remainder && used < 31) {
    remainder *= 10;
    output[used++] = '0' + remainder / scale;
    remainder %= scale;
  }
  output[used] = 0;
}
