/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "event_log.h"
#include "settings.h"
#include "brightness.h"
#include "log_display.h"

/* Application-owned values only. No configuration, credential or socket owner
 * may be retained by the renderer. Strings are copied during presentation. */
typedef struct {
  bool ready, writes_allowed, writes_configured, always_writable;
  bool time_sync_available;
  bool update_check_available, update_install_available;
  char update_status[160], update_version[32], update_path[256];
  char time_sync_status[80];
  char network[129], address[16], hostname[70], username[33], root[112];
  // Short state heading plus two lines of user guidance; no secrets.
  char status[80], guidance[160], details[256], activity[4096];
  uint16_t port;
} AppUiSnapshot;
typedef enum {
  APP_UI_WIFI_OFFLINE,
  APP_UI_WIFI_SEARCHING,
  APP_UI_WIFI_CONNECTING,
  APP_UI_WIFI_CONNECTED
} AppUiWifiState;
typedef struct {
  bool battery_valid, clock_valid, storage_total_valid, storage_used_valid;
  uint8_t battery_percent;
  bool charging;  // Checked MCU charging state, not merely an attached adapter.
  uint16_t minute_of_day;  // Local time, 0..1439; no network deadline uses it.
  uint64_t storage_used_bytes, storage_total_bytes;
  AppUiWifiState wifi;
  bool signal_valid;
  int16_t signal_dbm;
} AppUiSystemStatus;
// Cached non-secret telemetry only; presentation never performs hardware I/O.
void app_ui_system_present(const AppUiSystemStatus *status);
typedef enum {
  APP_UI_NONE,
  APP_UI_UNLOCK,
  APP_UI_LOCK,
  APP_UI_DIAGNOSTICS,
  APP_UI_SHUTDOWN,
  APP_UI_REVEAL,
  APP_UI_DISPLAY_LEVEL,
  APP_UI_FILE_LEVEL,
  APP_UI_SAVE_SETTINGS,
  APP_UI_EDIT_LOGIN,
  APP_UI_EDIT_SETTINGS,
  APP_UI_FILE_TOGGLE,
  APP_UI_WRITE_PROTECT,
  APP_UI_UPLOAD_MODE,
  APP_UI_SYNC_TIME,
  APP_UI_CHECK_UPDATE,
  APP_UI_INSTALL_UPDATE,
  APP_UI_CANCEL_UPDATE
} AppUiAction;
/* Flush is synchronous and must not reenter LVGL or poll application owners. */
typedef void (*AppUiFlush)(
    int x, int y, int width, int height, const uint16_t *pixels);
bool app_ui_init(AppUiFlush flush, uint32_t (*milliseconds)(void));
void app_ui_present(const AppUiSnapshot *snapshot);
void app_ui_poll(uint32_t held, uint32_t down, uint32_t milliseconds);
bool app_ui_logs_focused(void);
AppUiAction app_ui_action(void);
/* Only call in response to REVEAL; copied into a private, erased buffer. */
void app_ui_password(const char *password);
void app_ui_touch(bool pressed, unsigned x, unsigned y);

/* Top-screen log presentation uses the existing 66-column ring layout. The
 * native logger owns scrolling and passes only the current visible rows. */
#define APP_UI_LOG_ROWS 19u
/* Call after app_ui_init. The donor 256-glyph, 6x10 bitmap stays borrowed for
 * the process lifetime; failure leaves the native text console available. */
bool app_ui_log_init(AppUiFlush flush, const uint8_t *font_bitmap);
void app_ui_log_present(const LogDisplayStatus *status,
                        const char rows[][LOG_COLUMNS + 1],
                        size_t row_count,
                        bool history);
void app_ui_log_focus(bool focused);

// Non-secret preferences, owned by main. Editing previews immediately; saving
// is an explicit asynchronous operation and never unlocks FTP mutations.
typedef struct {
  SettingsValues values;
  BrightnessLimits brightness;
  bool available, saving, dirty, restart_required;
  char status[80];
  char username[33];  // Current/pending public username; never the password.
} AppUiSettings;
void app_ui_settings_present(const AppUiSettings *settings);

// Consume a completed keyboard edit exactly once; caller owns/erases the
// result. No copy of the current password is supplied to the keyboard.
bool app_ui_take_login(SettingsLogin *login);

// Consume a non-secret numeric/name edit once. Main validates before staging.
bool app_ui_take_settings(SettingsValues *values);
