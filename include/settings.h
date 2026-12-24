/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Non-secret preferences. Brightness is a normalized fraction; sizes are bytes.
#define IPC_CMD9_SETTINGS_SAVE 0x4150u
#define SETTINGS_CONFIG_MAX 1536u
#define SCREEN_TIMEOUT_DEFAULT 300u
bool settings_timeout_valid(uint32_t seconds);
// Cycle through the same presets accepted by the INI and Save.
uint32_t settings_timeout_next(uint32_t seconds);
typedef struct {
  float brightness;
  uint32_t display_level, file_level;
  uint32_t port, log_file, log_file_max_bytes, log_keep_files;
  char mdns_hostname[64];  // Empty disables discovery. No .local suffix.
  uint32_t write_protect, direct_uploads, max_sessions, scrollback_bytes;
  int32_t timezone_offset_minutes;
  uint32_t passive_first, passive_last;
  uint32_t screen_timeout_seconds;  // Zero disables the idle timer.
  uint32_t new3ds_boost;  // Clock and L2 switch, retained on all consoles.
  char timezone[64];      // IANA name; empty preserves the legacy fixed offset.
  // Battery protection while discharging; both default on. See battery_guard.h.
  uint32_t low_battery_lock;        // Refuse new writes from the 5% alarm.
  uint32_t critical_battery_drain;  // Close storage, power off at the 0% alarm.
  uint32_t log_theme;  // On-screen log colors; index below SETTINGS_LOG_THEMES.
  uint32_t reserved[5];  // Zero; completes the final cache line.
} SettingsValues;
_Static_assert(sizeof(SettingsValues) == 224,
               "Settings owns complete cache lines");
enum {
  SETTINGS_USERNAME = 1u,
  SETTINGS_PASSWORD = 2u
};
// Optional edits only: an absent field preserves the current INI value.
// Never include this object in a UI snapshot or diagnostics. Erase after use.
typedef struct {
  uint32_t fields;
  char username[33], password[65];
  uint8_t reserved[26];
} SettingsLogin;
typedef struct {
  SettingsValues values;
  SettingsLogin login;
} SettingsRequest;
_Static_assert(sizeof(SettingsLogin) == 128, "Login owns complete cache lines");
_Static_assert(sizeof(SettingsRequest) == 352,
               "Request owns complete cache lines");
// Complete startup INI for an absent file, also used as the first-save base.
// Copies no terminator; returns bytes written, or zero if capacity is too
// small.
size_t settings_default_config(uint8_t *output, size_t capacity);
void settings_erase(void *buffer, size_t size);
bool settings_login_valid(const SettingsLogin *login);
// Per-field checks permit temporarily inconsistent port edits in the UI.
bool settings_values_valid(const SettingsValues *values);
// Complete port/range/session relationship; required before persistence.
bool settings_ports_valid(const SettingsValues *values);
// Locale-independent decimal syntax: 0/1, optionally 1-6 fractional digits.
bool settings_brightness_parse(const char *text, size_t length, float *value);
// Numeric editors accept only decimal digits within the native INI bounds.
bool settings_number(const char *text,
                     uint32_t minimum,
                     uint32_t maximum,
                     uint32_t *value);
bool settings_apply_on_save(const SettingsValues *values,
                            const SettingsValues *boot);
// On-screen log color themes. The INI stores a theme by name, so the order
// here may change between releases; the viewer's palette table follows it.
// Index 0 is the default.
#define SETTINGS_LOG_THEMES 10u
// "system", "solarized-light" and so on; NULL when out of range.
const char *settings_log_theme_key(uint32_t theme);
bool settings_log_theme_parse(const char *text, size_t length, uint32_t *theme);
// The theme after this one, wrapping to the first.
uint32_t settings_log_theme_next(uint32_t theme);
// Preserve unrelated lines byte-for-byte, including credentials and comments.
// Distinct buffers; failure returns no usable output. Caller erases both
// buffers.
bool settings_rewrite(const uint8_t *input,
                      size_t size,
                      const SettingsValues *values,
                      uint8_t *output,
                      size_t capacity,
                      size_t *written);
// As above, additionally replace only explicitly selected login fields.
// Input/output and request may contain credentials; erase after completion.
bool settings_rewrite_login(const uint8_t *input,
                            size_t size,
                            const SettingsValues *values,
                            const SettingsLogin *login,
                            uint8_t *output,
                            size_t capacity,
                            size_t *written);
// ARM9 application context, fixed SD INI only. Never changes FTP authorization.
uint32_t settings_save_native(const SettingsRequest *request);
// ARM11 asynchronous owner. Submission fails when another storage owner is
// busy.
bool settings_submit_native(const SettingsValues *values);
bool settings_submit_login_native(const SettingsValues *values,
                                  const SettingsLogin *login);
void settings_poll_native(void);
bool settings_busy_native(void);
bool settings_result_native(uint32_t *result);

// Exact binary-unit editing. Fractions are truncated to whole bytes; formatting
// preserves every byte when switching units (0=bytes, 1=KiB, 2=MiB).
bool settings_size_parse(const char *text, unsigned unit, uint32_t *bytes);
void settings_size_text(uint32_t bytes, unsigned unit, char output[32]);

// Endpoint/session edits require an FTP-only restart, not a console reboot.
bool settings_ftp_restart_required(const SettingsValues *values,
                                   const SettingsValues *active);
