/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "event_log.h"
#include "settings.h"
#include "brightness.h"
#include "log_display.h"

#define APP_UI_MAX_CLIENTS 32u
#define APP_UI_RECENT_FILES 4u
// Copied public metadata; counts are acknowledged downloads or received
// uploads, never a promise of durable storage. No total is available for every
// transfer.
typedef struct {
  bool authenticated, transferring, uploading;
  bool listing, finishing, cancelling, rate_valid;
  uint64_t session_id;
  uint8_t slot;
  uint32_t download_total;  // Zero for unknown/empty.
  uint64_t bytes, bytes_per_second;
  char peer[16], filename[96];
} AppUiTransfer;

typedef struct {
  bool uploading, failed, cancelled;
  uint64_t bytes;
  char filename[96], reason[64];
} AppUiFileResult;

/* Application-owned values only. No configuration, credential or socket owner
 * may be retained by the renderer. Strings are copied during presentation. */
typedef struct {
  bool low_battery;
  // Low-battery write lock: new changes are refused until charging starts,
  // under either protection setting, and a local unlock is unavailable.
  bool battery_locked;
  bool ready, writes_allowed, writes_configured, always_writable;
  bool time_sync_available, time_sync_busy;
  bool update_busy;
  uint32_t update_received_bytes, update_total_bytes;
  bool update_check_available, update_install_available;
  char update_status[160], update_version[32], update_path[256];
  char time_sync_status[80];
  char network[129], address[16], hostname[70], username[33], root[112];
  // Short state heading plus two lines of user guidance; no secrets.
  char status[80], guidance[160], details[256];
  unsigned client_count;
  AppUiTransfer clients[APP_UI_MAX_CLIENTS];
  unsigned recent_count;
  AppUiFileResult recent[APP_UI_RECENT_FILES];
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
  APP_UI_DISCONNECT,
  APP_UI_DIAGNOSTICS,
  APP_UI_SHUTDOWN,
  APP_UI_REVEAL,
  APP_UI_DISPLAY_LEVEL,
  APP_UI_FILE_LEVEL,
  APP_UI_SAVE_SETTINGS,
  APP_UI_CONFIRM_FTP_SAVE,
  APP_UI_CANCEL_FTP_SAVE,
  APP_UI_EDIT_LOGIN,
  APP_UI_EDIT_SETTINGS,
  APP_UI_FILE_TOGGLE,
  APP_UI_WRITE_PROTECT,
  APP_UI_UPLOAD_MODE,
  APP_UI_SYNC_TIME,
  APP_UI_CHECK_UPDATE,
  APP_UI_INSTALL_UPDATE,
  APP_UI_CANCEL_UPDATE,
  APP_UI_SAVE_AND_SHUTDOWN,
  APP_UI_CONFIRM_INTERRUPTION,
  APP_UI_CANCEL_SHUTDOWN
} AppUiAction;
/* Flush is synchronous and must not reenter LVGL or poll application owners. */
typedef void (*AppUiFlush)(
    int x, int y, int width, int height, const uint16_t *pixels);
bool app_ui_init(AppUiFlush flush, uint32_t (*milliseconds)(void));
void app_ui_present(const AppUiSnapshot *snapshot);
void app_ui_poll(uint32_t held, uint32_t down, uint32_t milliseconds);
// Once per interactive poll after app_ui_poll. True authorizes copying
// the just-refreshed framebuffers exactly once, including after confirmation.
bool app_ui_screenshot(bool pressed);
void app_ui_screenshot_notice(const char *message);
bool app_ui_logs_focused(void);
uint64_t app_ui_disconnect_target(unsigned *slot);
AppUiAction app_ui_action(void);
/* Only call in response to REVEAL; copied into a private, erased buffer. */
void app_ui_password(const char *password);
// Cancel a pending pointer gesture and conceal any revealed login on blanking.
void app_ui_screen_off(void);
// A physical POWER press always needs a fresh choice, even when FTP is idle.
void app_ui_power_pressed(bool transferring);
// Terminal screen after FTP and the radio have stopped. Only power off is
// accepted, even if the user puts the SD card back.
void app_ui_sd_removed(void);
// Called after the owner checks for live work at the final power-off boundary.
void app_ui_confirm_interruption(void);
// Release coordinates are ignored; LVGL retains the last pressed position.
void app_ui_touch(bool pressed, unsigned x, unsigned y);

/* Top-screen log presentation uses the existing 66-column ring layout. The
 * native logger owns scrolling and passes only the current visible rows. */
#define APP_UI_LOG_ROWS 19u
/* Call after app_ui_init. The donor 256-glyph, 6x10 bitmap stays borrowed for
 * the process lifetime; failure requires stopping before service startup. */
bool app_ui_log_init(AppUiFlush flush, const uint8_t *font_bitmap);
void app_ui_log_present(const LogDisplayStatus *status,
                        const char rows[][LOG_COLUMNS + 1],
                        size_t row_count,
                        bool history);
void app_ui_log_focus(bool focused);

// Non-secret preferences, owned by main. Brightness/log thresholds preview
// immediately; other edits wait for saving or restart. Saving is asynchronous
// and only disabling write protection explicitly allows new FTP mutations.
typedef struct {
  SettingsValues values;
  BrightnessLimits brightness;
  bool available, saving, dirty;
  bool performance_control;
  bool confirm_ftp_restart;
  unsigned restart_clients;
  char status[80];
  char username[33];  // Current/pending public username; never the password.
} AppUiSettings;
void app_ui_settings_present(const AppUiSettings *settings);

// Consume a completed keyboard edit exactly once; caller owns/erases the
// result. No copy of the current password is supplied to the keyboard.
bool app_ui_take_login(SettingsLogin *login);

// Consume a non-secret numeric/name edit once. Main validates before staging.
bool app_ui_take_settings(SettingsValues *values);
