/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "app_ui.h"
#include "lvgl.h"

// Private to source/ui. app_ui.c owns this context and the screen/dialog tree.
// Views borrow it only in application context; they create widgets or stage an
// action, never poll storage/network owners. Dialog close erases editor
// secrets.
/* Native HID bits, also used by the portable input/render harness. */
enum {
  KEY_CONFIRM = 1,
  KEY_BACK = 2,
  KEY_FOCUS = 4,
  KEY_DONE = 8,
  KEY_RIGHT = 16,
  KEY_LEFT = 32,
  KEY_UP = 64,
  KEY_DOWN = 128,
  KEY_NEXT_TAB = 256,
  KEY_PREVIOUS_TAB = 512
};
typedef enum {
  PAGE_CONNECT,
  PAGE_TRANSFERS,
  PAGE_SERVER,
  PAGE_SETTINGS,
  PAGE_COUNT
} UiPage;
typedef enum {
  DIALOG_NONE,
  DIALOG_LOGIN,
  DIALOG_SERVER,
  DIALOG_PASSWORD,
  DIALOG_KEYBOARD,
  DIALOG_ZONE,
  DIALOG_UPDATE,
  DIALOG_SHUTDOWN,
  DIALOG_SD_REMOVED,
  DIALOG_DISCONNECT,
  DIALOG_QR,
  DIALOG_FTP_RESTART,
  DIALOG_TIME
} UiDialog;
enum {
  EDIT_ZONE_SEARCH = 99,
  OPEN_LOGIN = 100,
  OPEN_SERVER,
  CLOSE_DIALOG,
  SHOW_QR = 169,
  OPEN_UPDATE = 170,
  UPDATE_ACTION,
  SHUTDOWN_DISCARD,
  OPEN_TIME,
  SERVER_PAGE = 180,  // Plus the page: Status, Network, About.
  TIME_SOURCE = 190,  // Plus an index into the snapshot's time sources.
  EDIT_USERNAME = 103,
  EDIT_PASSWORD,
  EDIT_HOSTNAME,
  EDIT_PORT,
  EDIT_LOG_SIZE,
  EDIT_LOG_COUNT,
  EDIT_SESSIONS,
  EDIT_SCROLLBACK,
  EDIT_TIMEZONE,
  EDIT_PASSIVE_FIRST,
  EDIT_PASSIVE_LAST,
  SETTINGS_GENERAL = 120,
  SETTINGS_FTP,
  SETTINGS_FILES,
  SETTINGS_LOG,
  SETTINGS_PORTS,
  SETTINGS_LOGIN,
  SETTINGS_SCREEN_TIMEOUT,
  SETTINGS_PERFORMANCE,
  SETTINGS_BATTERY_LOCK,
  SETTINGS_BATTERY_DRAIN,
  SETTINGS_LOG_APPEARANCE,
  SETTINGS_LOG_THEME,
  ZONE_BACK = 150,
  ZONE_SEARCH = 151,
  ZONE_MAP_LIST,
  ZONE_MAP_BACK,
  ZONE_ZOOM_OUT,
  ZONE_ZOOM_IN,
  ZONE_USE,
  ZONE_MAP,
  ZONE_ENTRY = 1000
};

// Modal poweroff state; main owns the save and subsequent drain.
typedef struct {
  bool logs, attempted;
  AppUiAction confirmation;
} UiShutdownView;

typedef struct {
  lv_obj_t *card, *name, *direction, *amount, *peer, *progress, *bar;
  uint64_t id, pressed;
} UiTransferRow;

typedef struct {
  lv_obj_t *screen, *content, *badge, *tabs[PAGE_COUNT];
  lv_obj_t *tabview, *settings_tabview, *pages[PAGE_COUNT];
  lv_obj_t *caption, *address, *port, *hostname, *network, *status,
      *permissions;
  lv_obj_t *viewport, *body, *buttons[12];
  lv_obj_t *transfer_summary, *transfer_hint, *recent_heading;
  lv_obj_t *recent_names[APP_UI_RECENT_FILES],
      *recent_results[APP_UI_RECENT_FILES];
  UiTransferRow transfer_rows[APP_UI_MAX_CLIENTS];
  unsigned transfer_row_count, disconnect_slot;
  uint64_t selected_client, disconnect_id;
  lv_obj_t *overlay, *dialog_viewport, *dialog_body, *dialog_buttons[9];
  // Detail dialogs: value widgets of the open view, its page switches and the
  // state last styled, so an unchanged snapshot restyles nothing.
  lv_obj_t *detail[10], *segments[3], *dialog_bar, *dialog_spinner;
  unsigned server_page, time_choice;
  uint32_t detail_state;
  AppUiSystemStatus system;
  unsigned button_count, focus[PAGE_COUNT], dialog_count, dialog_focus;
  UiPage page;
  lv_obj_t *brightness_slider, *time_sync_status, *time_spinner;
  lv_obj_t *update_spinner, *update_bar;
  lv_obj_t *level_dropdowns[2];
  lv_obj_t *count_row, *count_spinbox, *count_less, *count_more;
  bool count_sessions;
  unsigned ftp_subpage;    // 0=main, 1=data ports, 2=login.
  unsigned logs_subpage;   // 0=main, 1=appearance.
  unsigned settings_page;  // General, FTP, Files, Logs.
  UiDialog dialog;
  UiShutdownView shutdown;
  AppUiFlush flush;
  AppUiAction action;
  AppUiSnapshot snapshot;
  AppUiSettings settings;
  lv_obj_t *keyboard, *keyboard_field, *keyboard_hint;
  unsigned size_unit;
  unsigned editor;
  char zone_prefix[64];
  char zone_query[64];
  bool zone_map, zone_results, zone_moving;
  unsigned zone_selected, zone_map_focus;
  int zone_x, zone_y;
  lv_obj_t *zone_map_controls[7], *zone_marker, *zone_caption;
  lv_obj_t *zone_list;
  unsigned zone_focus, zone_total;
  bool keyboard_password, keyboard_upper, keyboard_symbols;
  bool settings_edit_ready;
  SettingsValues settings_edit;
  char keyboard_text[65];
  SettingsLogin keyboard_result;
  // Static label storage for a revealed password. Its bytes never enter a
  // formatted buffer or LVGL-owned text, and closing the dialog erases them.
  char secret[65];
  bool secret_shown;
  bool qr_private;
  uint32_t now, rendered, revealed, repeat_at, repeat_key;
  bool initialized, logs, touching;
  bool page_rebuild_pending;
  unsigned touch_x, touch_y;
} UiContext;

extern UiContext ui;

// Core owns close/secret erasure, global focus and event-to-action routing.
void ui_close_dialog(void);
void ui_log_sd_removed(void);
void ui_screenshot_cancel(void);
bool ui_screenshot_click(lv_obj_t *target);
bool ui_screenshot_input(uint32_t down);
void ui_qr_show(void);
void ui_qr_release(void);
void ui_refresh_focus(void);
void ui_clicked(lv_event_t *event);
// Shared styling helpers create children in the caller-owned tree.
lv_obj_t *ui_progress_bar(
    lv_obj_t *parent, int x, int y, int width, int height);
lv_obj_t *ui_area(
    lv_obj_t *parent, int x, int y, int width, int height, bool card);
lv_obj_t *ui_label(lv_obj_t *parent,
                   int x,
                   int y,
                   int width,
                   const lv_font_t *font,
                   const char *text,
                   bool wrap);
void ui_set_text(lv_obj_t *object, const char *text);
void ui_enabled(lv_obj_t *object, bool value);
lv_obj_t *ui_button(lv_obj_t *parent,
                    const char *text,
                    int x,
                    int y,
                    int width,
                    int height,
                    unsigned action);
void ui_page_button(const char *text, int x, int y, unsigned action);
void ui_button_text(lv_obj_t *object, const char *text);
lv_obj_t *ui_spinner(lv_obj_t *parent, int x, int y, int size);
// "512 B", "1.5 MiB": one decimal above bytes, binary units.
void ui_format_amount(char *output, size_t capacity, uint64_t bytes);
// Settings use aligned values, editor chevrons, cycle arrows and visual
// switches. These retain the same application-owned actions as plain buttons.
void ui_setting_button(const char *text, int x, int y, unsigned action);
void ui_setting_text(lv_obj_t *object, const char *text);
void ui_setting_checked(lv_obj_t *object, bool checked);
// Editors borrow the staged settings and publish one result through ui.action.
void ui_keyboard_open(unsigned editor);
void ui_keyboard_input(unsigned key);
void ui_keyboard_poll(uint32_t down, uint32_t direction);
// Timezone navigation stays memory-only; close releases its widget tree.
void ui_zone_open(const char *selected_entry);
void ui_zone_back(void);
// Settings widgets borrow the current snapshot and stage edits; no I/O.
void ui_level_create(int x, int y, bool file);
void ui_count_create(int x, int y, bool sessions);
void ui_settings_controls_refresh(void);
void ui_settings_close_choices(void);
bool ui_settings_controls_poll(uint32_t down, uint32_t direction);
void ui_shutdown_present(void);
void ui_shutdown_close(void);
bool ui_shutdown_action(unsigned action);
void ui_settings_build(void);
void ui_settings_refresh(void);
void ui_zone_refresh_focus(void);
void ui_zone_poll(uint32_t down, uint32_t direction);
bool ui_zone_activate(unsigned action);

// Transfers owns widgets only; snapshots contain copied metadata.
void ui_transfers_input(uint32_t down);
void ui_transfers_build(void);
void ui_transfers_refresh(void);

void ui_ftp_restart_present(void);
// Display name of an on-screen log theme ("Solarized Dark").
const char *ui_log_theme_name(unsigned index);

// Detail dialogs (login, server, update, time) show copied snapshot values as
// labelled tiles on one fixed card. They own widgets only and never scroll.
void ui_login_open(bool revealed);
void ui_login_reveal(void);  // After the caller fills ui.secret.
void ui_server_open(void);
void ui_update_open(void);
void ui_time_open(void);
void ui_details_present(void);
void ui_details_tick(void);
// Left/Right turn the pages of Server details.
void ui_details_poll(uint32_t down);
bool ui_details_activate(unsigned action);

// Fixed-size tabview with explicit styling and touch swiping disabled.
lv_obj_t *ui_tabview_create(lv_obj_t *parent, bool main_tabs);
lv_obj_t *ui_tabview_add(lv_obj_t *tabview,
                         const char *name,
                         unsigned index,
                         bool main_tabs);

// Map/search prototype owns only widgets; selections stage existing settings.
void ui_zone_map_open(bool results);
void ui_zone_map_start(void);
void ui_zone_map_poll(uint32_t down);
void ui_zone_map_focus(void);
bool ui_zone_map_activate(unsigned action);
void ui_zone_map_back(void);
void ui_zone_map_release(void);
