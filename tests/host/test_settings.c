/* SPDX-License-Identifier: GPL-3.0-only */
#include "settings.h"
#include "event_log.h"
#include "brightness.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "brightness_fixture.h"

static void size_units(void) {
  char text[32];
  uint32_t result;
  const uint32_t values[] = {
      0, 1, 1650, 4095, 4096, 1048575, 1048576, 8388608, UINT32_MAX};
  for (unsigned unit = 0; unit < 3; ++unit) {
    for (unsigned i = 0; i < sizeof(values) / sizeof(*values); ++i) {
      settings_size_text(values[i], unit, text);
      assert(settings_size_parse(text, unit, &result) && result == values[i]);
    }
  }
  assert(settings_size_parse("1.5", 2, &result) && result == 1572864);
  assert(!settings_size_parse("1.2.3", 1, &result));
  assert(!settings_size_parse("4294967296", 0, &result));
  assert(!settings_size_parse("-1", 1, &result));
  assert(!settings_size_parse("1.", 1, &result));
}
int main(void) {
  size_units();
  SettingsValues values = {.brightness = 0.4f,
                           .passive_first = 50010,
                           .passive_last = 50073,
                           .display_level = 1,
                           .file_level = 3,
                           .port = 2121,
                           .mdns_hostname = "firmftp",
                           .log_file_max_bytes = 1048576,
                           .log_keep_files = 8,
                           .write_protect = 1,
                           .max_sessions = 4,
                           .scrollback_bytes = 196608};
  const char input[] =
      "# private\r\nschema=firmftp-v1\r\npassword= #= untouched \r\n"
      "passive_first=50010\npassive_last=50073\n"
      "log_level=info\nlog_display_level=info\nexport_root=sd:/Shared/";
  uint8_t output[SETTINGS_CONFIG_MAX + 1] = {0};
  size_t size;
  assert(settings_rewrite((void *)input,
                          strlen(input),
                          &values,
                          output,
                          sizeof(output) - 1,
                          &size));
  assert(strstr((char *)output, "password= #= untouched \r\n"));
  assert(!strstr((char *)output, "export_root="));
  assert(strstr((char *)output, "log_level=info\nlog_display_level=warn\n"));
  assert(strstr((char *)output, "brightness=0.400000\nlog_file_level=debug\n"));
  assert(strstr((char *)output, "timezone=\n"));
  // A save always writes the on-screen log theme by name.
  assert(strstr((char *)output, "\nlog_theme=system\n"));
  uint8_t again[SETTINGS_CONFIG_MAX];
  size_t again_size;
  assert(settings_rewrite(
      output, size, &values, again, sizeof(again), &again_size));
  assert(size == again_size && !memcmp(output, again, size));
  assert(!settings_rewrite(
             (void *)input, strlen(input), &values, output, 16, &size) &&
         !size);
  strcpy(values.timezone, "America/Los_Angeles");
  assert(settings_rewrite((void *)input,
                          strlen(input),
                          &values,
                          output,
                          sizeof(output) - 1,
                          &size));
  output[size] = 0;
  assert(strstr((char *)output, "timezone=America/Los_Angeles\n"));
  assert(!strstr((char *)output, "timezone_offset_minutes="));
  const char old_offset[] = "schema=firmftp-v1\ntimezone_offset_minutes=-480\n";
  values.timezone_offset_minutes = -480;
  assert(settings_rewrite((const uint8_t *)old_offset,
                          strlen(old_offset),
                          &values,
                          output,
                          sizeof(output) - 1,
                          &size));
  output[size] = 0;
  assert(strstr((char *)output, "timezone=America/Los_Angeles\n"));
  assert(!strstr((char *)output, "timezone_offset_minutes="));
  assert(settings_rewrite(
      output, size, &values, again, sizeof(again), &again_size));
  assert(again_size == size && !memcmp(output, again, size));
  SettingsValues same_zone = values;
  same_zone.timezone_offset_minutes = 0;
  assert(!settings_apply_on_save(&values, &same_zone));
  values.timezone[0] = 0;
  assert(settings_rewrite((const uint8_t *)old_offset,
                          strlen(old_offset),
                          &values,
                          output,
                          sizeof(output) - 1,
                          &size));
  output[size] = 0;
  assert(strstr((char *)output, "timezone_offset_minutes=-480\n"));
  values.timezone_offset_minutes = 0;
  strcpy(values.timezone, "../Etc/UTC");
  assert(!settings_values_valid(&values));
  memset(values.timezone, 0, sizeof(values.timezone));
  const char duplicate[] =
      "schema=firmftp-v1\nbrightness=0.2\nbrightness=0.4\n";
  assert(!settings_rewrite((void *)duplicate,
                           strlen(duplicate),
                           &values,
                           output,
                           sizeof(output),
                           &size));
  const char malformed[] = "schema=other\npassword=keep\n";
  assert(!settings_rewrite((void *)malformed,
                           strlen(malformed),
                           &values,
                           output,
                           sizeof(output),
                           &size));
  SettingsLogin login = {.fields = SETTINGS_USERNAME, .username = "new user"};
  memset(output, 0, sizeof(output));
  assert(settings_login_valid(&login));
  assert(settings_rewrite_login((void *)input,
                                strlen(input),
                                &values,
                                &login,
                                output,
                                sizeof(output) - 1,
                                &size));
  assert(strstr((char *)output, "username=new user\n"));
  assert(strstr((char *)output, "password= #= untouched \r\n"));
  login.fields |= SETTINGS_PASSWORD;
  strcpy(login.password, " #= : printable password ");
  memset(output, 0, sizeof(output));
  assert(settings_rewrite_login((void *)input,
                                strlen(input),
                                &values,
                                &login,
                                output,
                                sizeof(output) - 1,
                                &size));
  assert(strstr((char *)output, "password= #= : printable password \n"));
  assert(!strstr((char *)output, "export_root="));
  assert(!strstr((char *)output, "untouched"));
  assert(settings_rewrite_login(
      output, size, &values, &login, again, sizeof(again), &again_size));
  assert(size == again_size && !memcmp(output, again, size));
  // IPC rejects malformed/hidden data before any filesystem operation.
  const SettingsLogin valid = login;
  login.fields |= 4;
  assert(!settings_login_valid(&login));
  login = valid;
  login.reserved[0] = 1;
  assert(!settings_login_valid(&login));
  login = valid;
  login.username[1] = ':';
  assert(!settings_login_valid(&login));
  login = valid;
  login.password[0] = '\n';
  assert(!settings_login_valid(&login));
  login.password[0] = (char)0x80;
  assert(!settings_login_valid(&login));
  login = valid;
  login.password[64] = '!';  // No hidden bytes beyond the terminator.
  assert(!settings_login_valid(&login));
  memset(login.password, 'x', sizeof(login.password));
  assert(!settings_login_valid(&login));
  login.password[64] = 0;
  memset(login.username, 'x', sizeof(login.username) - 1);
  login.username[32] = 0;
  assert(settings_login_valid(&login));
  login.fields = SETTINGS_USERNAME;  // Unselected fields must be empty.
  assert(!settings_login_valid(&login));
  settings_erase(login.password, sizeof(login.password));
  assert(settings_login_valid(&login));
  settings_erase(login.username, sizeof(login.username));
  assert(!settings_login_valid(&login));
  assert(!settings_rewrite_login((void *)input,
                                 strlen(input),
                                 &values,
                                 &login,
                                 output,
                                 sizeof(output),
                                 &size) &&
         size == 0);
  login.fields = 0;
  assert(settings_login_valid(&login));
  const SettingsValues defaults = values;
  assert(!settings_apply_on_save(&values, &defaults));
  values.file_level = 2;
  assert(!settings_apply_on_save(&values, &defaults));
  values.write_protect = !defaults.write_protect;
  values.direct_uploads = !defaults.direct_uploads;
  assert(!settings_apply_on_save(&values, &defaults));
  values.port = 2222;
  assert(!settings_apply_on_save(&values, &defaults));
  assert(settings_ftp_restart_required(&values, &defaults));
  const uint32_t bad_ports[] = {0, 65536, UINT32_MAX};
  for (unsigned i = 0; i < 3; ++i) {
    values = defaults;
    values.port = bad_ports[i];
    assert(!settings_values_valid(&values));
  }
  // Low ports work without an OS privilege boundary. Zero still requests
  // automatic assignment in lwIP and is not a valid configured endpoint.
  const uint32_t valid_ports[] = {1, 21, 1023, 1024, 2121, 65535};
  for (unsigned i = 0; i < sizeof(valid_ports) / sizeof(*valid_ports); ++i) {
    values = defaults;
    values.port = valid_ports[i];
    assert(settings_values_valid(&values) && settings_ports_valid(&values));
  }
  values = defaults;
  values.port = 21;
  values.passive_first = 1;
  values.passive_last = 4;
  assert(settings_values_valid(&values) && settings_ports_valid(&values));
  values.passive_last = 3;
  assert(
      !settings_ports_valid(&values));  // Not enough ports for four sessions.
  values.passive_last = 21;
  assert(!settings_ports_valid(&values));  // Control/data overlap.
  values.passive_first = 0;
  assert(!settings_values_valid(&values) && !settings_ports_valid(&values));
  values.passive_first = 1;
  values.passive_last = 0;
  assert(!settings_values_valid(&values) && !settings_ports_valid(&values));
  const char *const bad_names[] = {
      "-start", "end-", "a.local", "two words", "a_b"};
  for (unsigned i = 0; i < 5; ++i) {
    values = defaults;
    strcpy(values.mdns_hostname, bad_names[i]);
    assert(!settings_values_valid(&values));
  }
  values = defaults;
  memset(values.mdns_hostname, 'a', 64);
  assert(!settings_values_valid(&values));
  values.mdns_hostname[63] = 0;
  assert(settings_values_valid(&values));
  values.mdns_hostname[0] = 0;
  assert(settings_values_valid(&values));
  values = defaults;
  values.log_file = 2;
  assert(!settings_values_valid(&values));
  values = defaults;
  values.log_file_max_bytes = 4095;
  assert(!settings_values_valid(&values));
  values.log_file_max_bytes = 16777217;
  assert(!settings_values_valid(&values));
  values = defaults;
  values.log_keep_files = 0;
  assert(!settings_values_valid(&values));
  values.log_keep_files = 33;
  assert(!settings_values_valid(&values));
  values = defaults;
  values.port = 50073;
  assert(!settings_rewrite(
      (void *)input, strlen(input), &values, output, sizeof(output), &size));
  values = defaults;
  const char *const malformed_ranges[] = {
      "schema=firmftp-v1\npassive_first=50010\npassive_first=50011\n",
      "schema=firmftp-v1\npassive_last=50009\npassive_last=50010\n",
      "schema=firmftp-v1\npassive_first=50010\npassive_first=50011\npassive_"
      "last=50073\n",
      "schema=firmftp-v1\npassive_last=70000\npassive_last=50010\n",
      "schema=firmftp-v1\npassive_first=50010\npassive_last=50073\nlog_file="
      "1\nallow_log_write=1\n"};
  for (unsigned i = 0; i < 5; ++i) {
    assert(!settings_rewrite((void *)malformed_ranges[i],
                             strlen(malformed_ranges[i]),
                             &values,
                             output,
                             sizeof(output),
                             &size) &&
           !size);
  }
  values = defaults;
  values.write_protect = 2;
  assert(!settings_values_valid(&values));
  values = defaults;
  values.direct_uploads = 2;
  assert(!settings_values_valid(&values));
  values = defaults;
  values.timezone_offset_minutes = -841;
  assert(!settings_values_valid(&values));
  values = defaults;
  values.scrollback_bytes = LOG_SCROLLBACK_MIN - 1;
  assert(!settings_values_valid(&values));
  values = defaults;
  values.max_sessions = 0;
  assert(!settings_values_valid(&values));
  values.max_sessions = 32;
  values.passive_last = 50011;
  const char *narrow_range =
      "schema=firmftp-v1\npassive_first=50010\npassive_last=50011\n";
  assert(!settings_rewrite((void *)narrow_range,
                           strlen(narrow_range),
                           &values,
                           output,
                           sizeof(output),
                           &size));
  values.max_sessions = 2;
  assert(settings_rewrite((void *)narrow_range,
                          strlen(narrow_range),
                          &values,
                          output,
                          sizeof(output),
                          &size));
  uint32_t number = 0;
  assert(settings_number("65535", 1, 65535, &number) && number == 65535);
  const char *const bad_numbers[] = {
      "", "-1", " 1024", "1x", "65536", "999999999999999999999"};
  for (unsigned i = 0; i < 6; ++i) {
    assert(!settings_number(bad_numbers[i], 1, 65535, &number));
  }
  values.brightness = -0.1f;
  assert(!settings_values_valid(&values));
  values.brightness = NAN;
  assert(!settings_values_valid(&values));
  values.brightness = 0.4f;
  values.new3ds_boost = 2;
  assert(!settings_values_valid(&values));
  values.new3ds_boost = 1;
  values.low_battery_lock = 2;
  assert(!settings_values_valid(&values));
  values.low_battery_lock = 1;
  values.critical_battery_drain = 2;
  assert(!settings_values_valid(&values));
  values.critical_battery_drain = 0;
  assert(settings_values_valid(&values));
  // Padding stays zero for whole-struct comparison.
  const size_t last_reserved =
      sizeof(values.reserved) / sizeof(values.reserved[0]) - 1;
  values.reserved[last_reserved] = 1;
  assert(!settings_values_valid(&values));
  values.reserved[last_reserved] = 0;
  values.reserved[0] = 1;
  assert(!settings_values_valid(&values));
  values.reserved[0] = 0;
  // Log themes: every index has a name that parses back to it, the last one
  // steps to the first, and an existing line is replaced rather than repeated.
  static const char *const theme_names[SETTINGS_LOG_THEMES] = {
      "system",
      "solarized-light",
      "solarized-dark",
      "gruvbox-dark",
      "dracula",
      "nord",
      "catppuccin-mocha",
      "tokyo-night",
      "atom-one-dark",
      "rose-pine"};
  for (uint32_t theme = 0; theme < SETTINGS_LOG_THEMES; ++theme) {
    const char *name = settings_log_theme_key(theme);
    uint32_t parsed = UINT32_MAX;
    assert(name && !strcmp(name, theme_names[theme]));
    assert(settings_log_theme_parse(name, strlen(name), &parsed) &&
           parsed == theme);
    assert(settings_log_theme_next(theme) == (theme + 1) % SETTINGS_LOG_THEMES);
    values.log_theme = theme;
    assert(settings_values_valid(&values));
    const char themed[] = "schema=firmftp-v1\nlog_theme=system\n";
    assert(settings_rewrite((void *)themed,
                            strlen(themed),
                            &values,
                            output,
                            sizeof(output) - 1,
                            &size));
    output[size] = 0;
    char line[48];
    snprintf(line, sizeof(line), "\nlog_theme=%s\n", name);
    const char *first = strstr((char *)output, line);
    assert(first && !strstr(first + strlen(line) - 1, "log_theme="));
    assert(theme == 0 || !strstr((char *)output, "log_theme=system"));
  }
  uint32_t untouched = 7;
  assert(!settings_log_theme_key(SETTINGS_LOG_THEMES));
  assert(!settings_log_theme_parse("System", 6, &untouched) && untouched == 7);
  assert(!settings_log_theme_parse("syste", 5, &untouched));
  assert(!settings_log_theme_parse("system ", 7, &untouched));
  assert(!settings_log_theme_parse("", 0, &untouched));
  assert(!settings_log_theme_parse(NULL, 0, &untouched));
  assert(!settings_log_theme_parse("nord", 4, NULL));
  values.log_theme = SETTINGS_LOG_THEMES;
  assert(!settings_values_valid(&values));
  values.log_theme = 0;
  values.file_level = 4;
  assert(!settings_values_valid(&values));
  const char *valid_fractions[] = {"0", "1", "0.0", "1.000000", "0.123456"};
  float fraction;
  for (unsigned i = 0; i < sizeof(valid_fractions) / sizeof(*valid_fractions);
       ++i) {
    assert(settings_brightness_parse(
        valid_fractions[i], strlen(valid_fractions[i]), &fraction));
    assert(fraction >= 0.0f && fraction <= 1.0f);
  }
  const char *invalid_fractions[] = {"",
                                     "0.",
                                     ".5",
                                     "-0.1",
                                     "1.000001",
                                     "NaN",
                                     "inf",
                                     "1e0",
                                     "00.5",
                                     " 0.5",
                                     "0.1234567"};
  for (unsigned i = 0;
       i < sizeof(invalid_fractions) / sizeof(*invalid_fractions);
       ++i) {
    assert(!settings_brightness_parse(
        invalid_fractions[i], strlen(invalid_fractions[i]), &fraction));
  }
  values = defaults;
  values.passive_first = 50000;
  values.passive_last = 50255;
  assert(settings_ports_valid(&values));
  values.passive_last = 50256;
  assert(settings_values_valid(&values) && !settings_ports_valid(&values));
  values.passive_last = 49999;
  assert(!settings_ports_valid(&values));
  values.passive_first = 65504;
  values.passive_last = 65535;
  values.max_sessions = 32;
  assert(settings_ports_valid(&values));
  values.port = 65535;
  assert(!settings_ports_valid(&values));
  BrightnessCalibration calibration;
  BrightnessLimits limits;
  uint8_t revision;
  calibration_fixture();
  for (unsigned model = 0; model < 6; ++model) {
    assert(brightness_calibration(
        hwcal, sizeof(hwcal), model, &calibration, &limits, &revision));
    bool newer = model == 2 || model == 4 || model == 5;
    assert(limits.minimum == (newer ? 16u : 20u));
    assert(limits.maximum == (newer ? 142u : 117u));
    assert(limits.calibrated && revision == 18);
    assert(brightness_luminance(0.0f, limits) == limits.minimum);
    assert(brightness_luminance(1.0f, limits) == limits.maximum);
    assert(brightness_luminance(NAN, limits) == limits.minimum);
    assert(brightness_luminance(INFINITY, limits) == limits.minimum);
    assert(brightness_luminance(brightness_fraction(64, limits), limits) == 64);
    unsigned previous = 0;
    for (unsigned percent = 0; percent <= 100; ++percent) {
      unsigned nits = brightness_luminance(percent / 100.0f, limits);
      assert(nits >= previous && nits >= limits.minimum &&
             nits <= limits.maximum);
      previous = nits;
    }
    assert(brightness_clamp(0, limits) == limits.minimum);
    assert(brightness_clamp(255, limits) == limits.maximum);
  }
  assert(!brightness_calibration(
      hwcal, sizeof(hwcal) - 1, 0, &calibration, &limits, &revision));
  assert(!brightness_calibration(
      hwcal, sizeof(hwcal), 6, &calibration, &limits, &revision));
  hwcal[BRIGHTNESS_CAL_OFFSET] ^= 1;
  assert(!brightness_calibration(
      hwcal, sizeof(hwcal), 0, &calibration, &limits, &revision));
  const float invalid[] = {NAN, INFINITY, -100.0f, 1000.0f};
  for (unsigned i = 0; i < 4; ++i) {
    calibration_fixture();
    coefficient(1, invalid[i]);
    seal();
    assert(!brightness_calibration(
        hwcal, sizeof(hwcal), 0, &calibration, &limits, &revision));
  }
  calibration_fixture();
  put16(hwcal + BRIGHTNESS_CAL_OFFSET + 52, 0);
  seal();
  assert(!brightness_calibration(
      hwcal, sizeof(hwcal), 0, &calibration, &limits, &revision));
  calibration_fixture();
  hwcal[15] = 0;
  assert(!brightness_calibration(
      hwcal, sizeof(hwcal), 0, &calibration, &limits, &revision));
  assert(brightness_fallback().maximum == 64 &&
         !brightness_fallback().calibrated);
  puts(
      "Settings: preserved INI fields, bounded edits, calibration "
      "CRC/numeric/model guards PASS");
}
