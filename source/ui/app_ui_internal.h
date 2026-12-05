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
  KEY_SHUTDOWN = 8,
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
  DIALOG_COUNT,
  DIALOG_ZONE,
  DIALOG_UPDATE
} UiDialog;
enum {
  OPEN_LOGIN = 100,
  OPEN_SERVER,
  CLOSE_DIALOG,
  OPEN_UPDATE = 170,
  UPDATE_ACTION,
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
  SETTINGS_SCREEN = 120,
  SETTINGS_FTP,
  SETTINGS_FILES,
  SETTINGS_LOG,
  SETTINGS_PORTS,
  SETTINGS_LOGIN,
  COUNT_LESS,
  COUNT_MORE,
  COUNT_DONE,
  ZONE_BACK = 150,
  KEYBOARD_ACTION = 200,
  ZONE_ENTRY = 1000
};

typedef struct {
  lv_obj_t *screen, *content, *badge, *tabs[PAGE_COUNT];
  lv_obj_t *caption, *address, *port, *hostname, *network, *status,
      *permissions;
  lv_obj_t *viewport, *body, *buttons[12];
  lv_obj_t *overlay, *dialog_viewport, *dialog_body, *dialog_buttons[9];
  unsigned button_count, focus[PAGE_COUNT], dialog_count, dialog_focus;
  UiPage page;
  lv_obj_t *brightness_slider, *time_sync_status;
  unsigned ftp_subpage;    // 0=main, 1=data ports, 2=login.
  unsigned settings_page;  // Screen, FTP, Files, Logs.
  UiDialog dialog;
  AppUiFlush flush;
  AppUiAction action;
  AppUiSnapshot snapshot;
  AppUiSettings settings;
  lv_obj_t *keyboard_buttons[50], *keyboard_field, *keyboard_hint;
  unsigned keyboard_focus, keyboard_count, size_unit, log_count;
  unsigned editor;
  char zone_prefix[64];
  lv_obj_t *zone_list;
  unsigned zone_focus, zone_total;
  bool keyboard_password, keyboard_upper, keyboard_symbols;
  bool settings_edit_ready;
  SettingsValues settings_edit;
  char keyboard_text[65], keyboard_display[65];
  SettingsLogin keyboard_result;
  // Static label storage: both credential fields, labels and separators.
  // Password bytes never enter the general details buffer or LVGL-owned text.
  char secret[128];
  uint32_t now, rendered, revealed, repeat_at, repeat_key;
  bool initialized, logs, touching;
  unsigned touch_x, touch_y;
} UiContext;

extern UiContext ui;

// Core owns close/secret erasure, global focus and event-to-action routing.
void ui_close_dialog(void);
void ui_refresh_focus(void);
void ui_clicked(lv_event_t *event);
// Shared styling helpers create children in the caller-owned tree.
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
// Editors borrow the staged settings and publish one result through ui.action.
void ui_keyboard_open(unsigned editor);
void ui_keyboard_input(unsigned key);
// Timezone navigation stays memory-only; close releases its widget tree.
void ui_zone_open(const char *selected_entry);
void ui_zone_back(void);
void ui_count_open(void);
void ui_settings_build(void);
void ui_settings_refresh(void);
void ui_zone_refresh_focus(void);
void ui_zone_poll(uint32_t down, uint32_t direction);
bool ui_zone_activate(unsigned action);
