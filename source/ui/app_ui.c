/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui.h"
#include "hostname.h"
#include "timezone.h"
#include "ftp_memory.h"
#include "lvgl.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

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
  DIALOG_ZONE
} UiDialog;
enum {
  OPEN_LOGIN = 100,
  OPEN_SERVER,
  CLOSE_DIALOG,
  EDIT_USERNAME,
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

static FTP_WORK struct {
  lv_obj_t *screen, *content, *badge, *tabs[PAGE_COUNT];
  lv_obj_t *caption, *address, *port, *hostname, *network, *status,
      *permissions;
  lv_obj_t *viewport, *body, *buttons[12];
  lv_obj_t *overlay, *dialog_viewport, *dialog_body, *dialog_buttons[9];
  unsigned button_count, focus[PAGE_COUNT], dialog_count, dialog_focus;
  UiPage page;
  lv_obj_t *brightness_slider;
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
} ui;

static void present_page(void);
static void present_dialog(void);
static void refresh_focus(void);
static void clicked(lv_event_t *event);
static void keyboard_input(unsigned key);
static void build_page(void);
static void open_count(void);
static void open_zone(const char *selected_entry);
static void zone_back(void);

static void erase_secret(void) {
  volatile char *byte = ui.secret;
  for (size_t i = 0; i < sizeof(ui.secret); ++i) {
    byte[i] = 0;
  }
}
static void close_dialog(void) {
  if (ui.overlay) {
    lv_obj_delete(ui.overlay);
  }
  ui.overlay = ui.dialog_body = ui.dialog_viewport = ui.zone_list = NULL;
  ui.dialog = DIALOG_NONE;
  ui.dialog_count = 0;
  ui.keyboard_field = ui.keyboard_hint = NULL;
  settings_erase(ui.keyboard_text, sizeof(ui.keyboard_text));
  settings_erase(ui.keyboard_display, sizeof(ui.keyboard_display));
  erase_secret();
  refresh_focus();
}
static void flush_pixels(lv_display_t *display,
                         const lv_area_t *area,
                         uint8_t *pixels) {
  ui.flush(area->x1,
           area->y1,
           area->x2 - area->x1 + 1,
           area->y2 - area->y1 + 1,
           (const uint16_t *)pixels);
  lv_display_flush_ready(display);
}
static void touch_read(lv_indev_t *input, lv_indev_data_t *data) {
  (void)input;
  data->point.x = ui.touch_x;
  data->point.y = ui.touch_y;
  data->state = ui.touching ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static lv_obj_t *area(
    lv_obj_t *parent, int x, int y, int width, int height, bool card) {
  lv_obj_t *object = lv_obj_create(parent);
  lv_obj_set_pos(object, x, y);
  lv_obj_set_size(object, width, height);
  lv_obj_set_style_pad_all(object, 0, 0);
  lv_obj_set_style_border_width(object, card ? 1 : 0, 0);
  lv_obj_set_style_border_color(object, lv_color_hex(0xd5e1e8), 0);
  lv_obj_set_style_radius(object, card ? 12 : 0, 0);
  lv_obj_set_style_bg_color(object, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_bg_opa(object, card ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_scrollable(object, false);
  return object;
}
static lv_obj_t *label(lv_obj_t *parent,
                       int x,
                       int y,
                       int width,
                       const lv_font_t *font,
                       const char *text,
                       bool wrap) {
  lv_obj_t *object = lv_label_create(parent);
  lv_obj_set_pos(object, x, y);
  lv_obj_set_width(object, width);
  lv_obj_set_style_text_font(object, font, 0);
  if (!wrap) {
    lv_obj_set_height(object, font->line_height + 2);
    lv_label_set_long_mode(object, LV_LABEL_LONG_MODE_DOTS);
  }
  lv_label_set_text(object, text);
  return object;
}
/* Avoid invalidation and heap churn on unchanged 250 ms snapshots. */
static void set_text(lv_obj_t *object, const char *text) {
  if (object && strcmp(lv_label_get_text(object), text)) {
    lv_label_set_text(object, text);
  }
}
static void enabled(lv_obj_t *object, bool value) {
  if (value) {
    lv_obj_remove_state(object, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(object, LV_STATE_DISABLED);
  }
}
static lv_obj_t *button(lv_obj_t *parent,
                        const char *text,
                        int x,
                        int y,
                        int width,
                        int height,
                        unsigned action) {
  lv_obj_t *object = lv_button_create(parent);
  lv_obj_set_pos(object, x, y);
  lv_obj_set_size(object, width, height);
  lv_obj_set_style_pad_all(object, 0, 0);
  lv_obj_set_click_focusable(object, false);
  lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(object, 10, 0);
  lv_obj_set_style_border_width(object, 1, 0);
  lv_obj_set_style_border_color(object, lv_color_hex(0xc4d5e0), 0);
  lv_obj_set_style_bg_color(object, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_bg_grad_color(object, lv_color_hex(0xe8f0f5), 0);
  lv_obj_set_style_bg_grad_dir(object, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_text_font(object, &lv_font_montserrat_14, 0);
  lv_obj_set_style_border_width(object, 2, LV_STATE_FOCUSED);
  lv_obj_set_style_border_color(
      object, lv_color_hex(0x159bd1), LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(object, lv_color_hex(0xc8eafa), LV_STATE_PRESSED);
  lv_obj_set_style_bg_grad_dir(object, LV_GRAD_DIR_NONE, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(object, lv_color_hex(0xe7edf1), LV_STATE_DISABLED);
  lv_obj_set_style_bg_grad_dir(object, LV_GRAD_DIR_NONE, LV_STATE_DISABLED);
  lv_obj_set_style_text_color(
      object, lv_color_hex(0x70818c), LV_STATE_DISABLED);
  lv_obj_t *caption = lv_label_create(object);
  lv_label_set_text(caption, text);
  lv_obj_center(caption);
  lv_obj_add_event_cb(
      object, clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)action);
  return object;
}
static void page_button(const char *text, int x, int y, unsigned action) {
  ui.buttons[ui.button_count++] = button(ui.content,
                                         text,
                                         x,
                                         y,
                                         148,
                                         ui.page == PAGE_CONNECT    ? 34
                                         : ui.page == PAGE_SETTINGS ? 30
                                                                    : 40,
                                         action);
}
static void button_text(lv_obj_t *object, const char *text) {
  lv_obj_t *caption = lv_obj_get_child(object, 0);
  set_text(caption, text);
  lv_obj_center(caption);
}
static void refresh_focus(void) {
  if (ui.button_count) {
    unsigned *focus = &ui.focus[ui.page];
    *focus %= ui.button_count;
    for (unsigned attempt = 0; attempt < ui.button_count; ++attempt) {
      if (!lv_obj_has_state(ui.buttons[*focus], LV_STATE_DISABLED)) {
        break;
      }
      *focus = (*focus + 1) % ui.button_count;
    }
    for (unsigned i = 0; i < ui.button_count; ++i) {
      if (!ui.logs && ui.dialog == DIALOG_NONE && i == *focus) {
        lv_obj_add_state(ui.buttons[i], LV_STATE_FOCUSED);
      } else {
        lv_obj_remove_state(ui.buttons[i], LV_STATE_FOCUSED);
      }
    }
  }
  if (ui.dialog == DIALOG_KEYBOARD) {
    for (unsigned i = 0; i < ui.keyboard_count; ++i) {
      if (i == ui.keyboard_focus) {
        lv_obj_add_state(ui.keyboard_buttons[i], LV_STATE_FOCUSED);
      } else {
        lv_obj_remove_state(ui.keyboard_buttons[i], LV_STATE_FOCUSED);
      }
    }
  }
  if (ui.dialog == DIALOG_ZONE) {
    for (unsigned i = 0; i <= ui.zone_total; ++i) {
      lv_obj_t *item = i < ui.zone_total ? lv_obj_get_child(ui.zone_list, i)
                                         : ui.dialog_buttons[0];
      if (i == ui.zone_focus) {
        lv_obj_add_state(item, LV_STATE_FOCUSED);
      } else {
        lv_obj_remove_state(item, LV_STATE_FOCUSED);
      }
    }
  }
  for (unsigned i = 0; i < ui.dialog_count; ++i) {
    if (i == ui.dialog_focus) {
      lv_obj_add_state(ui.dialog_buttons[i], LV_STATE_FOCUSED);
    } else {
      lv_obj_remove_state(ui.dialog_buttons[i], LV_STATE_FOCUSED);
    }
  }
}
static bool size_editor(void) {
  return ui.editor == EDIT_LOG_SIZE || ui.editor == EDIT_SCROLLBACK;
}
static bool numeric_editor(void) {
  return ui.editor >= EDIT_PORT;
}
static unsigned editor_limit(void) {
  switch (ui.editor) {
    case EDIT_USERNAME:
      return 32;
    case EDIT_PASSWORD:
      return 64;
    case EDIT_HOSTNAME:
      return 63;
    case EDIT_PORT:
    case EDIT_PASSIVE_FIRST:
    case EDIT_PASSIVE_LAST:
      return 5;
    case EDIT_LOG_SIZE:
    case EDIT_SCROLLBACK:
      return 30;
    case EDIT_TIMEZONE:
      return 4;
    default:
      return 2;
  }
}
static bool editor_character(char character) {
  if (numeric_editor()) {
    return character >= '0' && character <= '9';
  }
  if (ui.editor == EDIT_HOSTNAME) {
    return (character >= 'a' && character <= 'z') ||
           (character >= 'A' && character <= 'Z') ||
           (character >= '0' && character <= '9') || character == '-';
  }
  return ui.keyboard_password || character != ':';
}
// Build a candidate from current preferences; Done cannot accept invalid
// endpoint/rotation values. ARM9 repeats validation against the actual INI.
static bool editor_values(SettingsValues *values) {
  *values = ui.settings.values;
  if (ui.editor == EDIT_HOSTNAME) {
    memset(values->mdns_hostname, 0, sizeof(values->mdns_hostname));
    strcpy(values->mdns_hostname, ui.keyboard_text);
  } else if (ui.editor == EDIT_PORT) {
    if (!settings_number(ui.keyboard_text, 1024, 65535, &values->port)) {
      return false;
    }
  } else if (size_editor()) {
    uint32_t bytes;
    if (!settings_size_parse(ui.keyboard_text, ui.size_unit, &bytes)) {
      return false;
    }
    if (ui.editor == EDIT_LOG_SIZE) {
      values->log_file_max_bytes = bytes;
    } else {
      values->scrollback_bytes = bytes;
    }
  }
  if (ui.editor == EDIT_SESSIONS) {
    if (!settings_number(ui.keyboard_text, 1, 32, &values->max_sessions)) {
      return false;
    }
  } else if (ui.editor == EDIT_TIMEZONE) {
    bool negative = ui.keyboard_text[0] == '-';
    uint32_t minutes;
    if (!settings_number(ui.keyboard_text + negative, 0, 840, &minutes)) {
      return false;
    }
    values->timezone_offset_minutes =
        negative ? -(int32_t)minutes : (int32_t)minutes;
  }
  if (ui.editor == EDIT_PASSIVE_FIRST || ui.editor == EDIT_PASSIVE_LAST) {
    uint32_t *port = ui.editor == EDIT_PASSIVE_FIRST ? &values->passive_first
                                                     : &values->passive_last;
    if (!settings_number(ui.keyboard_text, 1024, 65535, port)) {
      return false;
    }
  }
  return settings_values_valid(values);
}

static const char *keyboard_map(void) {
  if (ui.keyboard_symbols) {
    return "!@#$%^&*()"
           "-_=+[]{}\\|"
           ";:'\",.<>/?"
           "`~01234567";
  }
  return ui.keyboard_upper ? "!@#$%^&*()"
                             "QWERTYUIOP"
                             "ASDFGHJKL:"
                             "ZXCVBNM<>?"
                           : "1234567890"
                             "qwertyuiop"
                             "asdfghjkl;"
                             "zxcvbnm,./";
}
static void refresh_keyboard(void) {
  size_t length = strlen(ui.keyboard_text);
  size_t visible = length > 25 ? 25 : length;
  settings_erase(ui.keyboard_display, sizeof(ui.keyboard_display));
  if (ui.keyboard_password) {
    memset(ui.keyboard_display, '*', visible);
  } else {
    memcpy(ui.keyboard_display, ui.keyboard_text + length - visible, visible);
  }
  // Keep the most recently entered characters visible with proportional
  // fonts too. This buffer holds only the username or password mask.
  while (visible) {
    lv_point_t extent;
    lv_text_get_size(&extent,
                     ui.keyboard_display,
                     &lv_font_montserrat_14,
                     0,
                     0,
                     LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    if (extent.x <= 232) {
      break;
    }
    memmove(ui.keyboard_display, ui.keyboard_display + 1, visible);
    --visible;
  }
  // Password bytes never enter LVGL label storage or its layout caches.
  lv_label_set_text_static(ui.keyboard_field, ui.keyboard_display);
  char hint[80];
  snprintf(hint,
           sizeof(hint),
           "%u/%u characters. Done keeps edit; B cancels.",
           (unsigned)length,
           editor_limit());
  const char *guidance = hint;
  if (ui.editor == EDIT_HOSTNAME) {
    guidance = "Name only (no .local). Blank disables discovery.";
  } else if (ui.editor == EDIT_PORT) {
    guidance = "1024-65535. Port conflicts are checked when saving.";
  } else if (ui.editor == EDIT_LOG_SIZE) {
    guidance = "4096-16777216 bytes per file (4 KiB-16 MiB).";
  } else if (ui.editor == EDIT_LOG_COUNT) {
    guidance = "Keep 1-32 files total, including the current log.";
  }
  if (ui.editor == EDIT_SESSIONS) {
    guidance = "1-32 sessions. Save checks that enough data ports exist.";
  } else if (ui.editor == EDIT_SCROLLBACK) {
    guidance = "1650-8388608 bytes of on-screen log history.";
  } else if (ui.editor == EDIT_TIMEZONE) {
    guidance = "UTC offset in minutes: -840 to 840. +/- changes sign.";
  }
  if (ui.editor == EDIT_PASSIVE_FIRST || ui.editor == EDIT_PASSIVE_LAST) {
    guidance = "1024-65535. Edit both endpoints; Save checks the range.";
  }
  set_text(ui.keyboard_hint, guidance);
  if (size_editor()) {
    uint32_t bytes;
    if (settings_size_parse(ui.keyboard_text, ui.size_unit, &bytes)) {
      snprintf(hint,
               sizeof(hint),
               "%lu bytes (%s)",
               (unsigned long)bytes,
               ui.editor == EDIT_LOG_SIZE ? "4 KiB-16 MiB" : "1650 B-8 MiB");
    } else {
      snprintf(
          hint, sizeof(hint), "Enter a size. KiB = 1024 B; MiB = 1048576 B.");
    }
    set_text(ui.keyboard_hint, hint);
    for (unsigned i = 0; i < 3; ++i) {
      lv_obj_set_style_bg_color(
          ui.keyboard_buttons[47 + i],
          lv_color_hex(i == ui.size_unit ? 0xc8eafa : 0xffffff),
          0);
    }
  }
  const char *map = keyboard_map();
  for (unsigned i = 0; i < 40; ++i) {
    char caption[2] = {map[i], 0};
    button_text(ui.keyboard_buttons[i], caption);
    enabled(ui.keyboard_buttons[i], editor_character(map[i]));
  }
  button_text(ui.keyboard_buttons[40],
              size_editor()                ? "."
              : ui.editor == EDIT_TIMEZONE ? "+/-"
              : ui.keyboard_upper          ? "Lower"
                                           : "Shift");
  button_text(ui.keyboard_buttons[41], ui.keyboard_symbols ? "ABC" : "Symbols");
  enabled(ui.keyboard_buttons[40], !ui.keyboard_symbols);
  enabled(ui.keyboard_buttons[42], ui.editor != EDIT_HOSTNAME);
  SettingsValues candidate;
  enabled(ui.keyboard_buttons[44],
          ui.editor >= EDIT_HOSTNAME ? editor_values(&candidate) : length != 0);
  refresh_focus();
}
static void open_keyboard(unsigned editor) {
  close_dialog();
  settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
  ui.dialog = DIALOG_KEYBOARD;
  ui.editor = editor;
  ui.keyboard_password = editor == EDIT_PASSWORD;
  ui.keyboard_upper = ui.keyboard_symbols = false;
  ui.keyboard_focus = 0;
  ui.keyboard_count = size_editor() ? 50 : 47;
  ui.size_unit = 0;
  if (editor == EDIT_USERNAME) {
    memcpy(
        ui.keyboard_text, ui.settings.username, sizeof(ui.settings.username));
  } else if (editor == EDIT_HOSTNAME) {
    memcpy(ui.keyboard_text, ui.settings.values.mdns_hostname, 64);
  } else if (numeric_editor()) {
    // Keep the signed UTC offset separate from unsigned resource limits.
    // Every unsigned setting fits in a signed long on both CPUs.
    if (editor == EDIT_TIMEZONE) {
      snprintf(ui.keyboard_text,
               sizeof(ui.keyboard_text),
               "%ld",
               (long)ui.settings.values.timezone_offset_minutes);
    } else {
      uint32_t number =
          editor == EDIT_PASSIVE_FIRST  ? ui.settings.values.passive_first
          : editor == EDIT_PASSIVE_LAST ? ui.settings.values.passive_last
          : editor == EDIT_SESSIONS     ? ui.settings.values.max_sessions
          : editor == EDIT_SCROLLBACK   ? ui.settings.values.scrollback_bytes
          : editor == EDIT_PORT         ? ui.settings.values.port
          : editor == EDIT_LOG_SIZE     ? ui.settings.values.log_file_max_bytes
                                        : ui.settings.values.log_keep_files;
      snprintf(ui.keyboard_text,
               sizeof(ui.keyboard_text),
               "%lu",
               (unsigned long)number);
    }
  }
  if (size_editor()) {
    uint32_t bytes = editor == EDIT_LOG_SIZE
                         ? ui.settings.values.log_file_max_bytes
                         : ui.settings.values.scrollback_bytes;
    ui.size_unit = bytes >= 1048576 ? 2 : bytes >= 1024 ? 1 : 0;
    settings_size_text(bytes, ui.size_unit, ui.keyboard_text);
  }
  ui.overlay = area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_color(ui.overlay, lv_color_hex(0xeaf1f6), 0);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_COVER, 0);
  lv_obj_t *card = area(ui.overlay, 4, 4, 312, 232, true);
  label(card,
        8,
        5,
        230,
        &lv_font_montserrat_16,
        editor == EDIT_PASSWORD        ? "New FTP password"
        : editor == EDIT_USERNAME      ? "FTP username"
        : editor == EDIT_HOSTNAME      ? "Discovery name"
        : editor == EDIT_PORT          ? "FTP port"
        : editor == EDIT_LOG_SIZE      ? "Size per log file"
        : editor == EDIT_SESSIONS      ? "Maximum sessions"
        : editor == EDIT_SCROLLBACK    ? "Log history size"
        : editor == EDIT_TIMEZONE      ? "Timezone offset"
        : editor == EDIT_PASSIVE_FIRST ? "First data port"
        : editor == EDIT_PASSIVE_LAST  ? "Last data port"
                                       : "Number of log files",
        false);
  ui.keyboard_field =
      label(card, 8, 32, 242, &lv_font_montserrat_14, "", false);
  ui.keyboard_hint = label(card, 8, 58, 296, &lv_font_montserrat_10, "", false);
  for (unsigned i = 0; i < 40; ++i) {
    ui.keyboard_buttons[i] = button(card,
                                    "",
                                    6 + (i % 10) * 30,
                                    76 + (i / 10) * 27,
                                    28,
                                    25,
                                    KEYBOARD_ACTION + i);
  }
  static const char *const captions[] = {
      "Shift", "Symbols", "Space", "Back", "Done"};
  for (unsigned i = 0; i < 5; ++i) {
    ui.keyboard_buttons[40 + i] = button(
        card, captions[i], 6 + i * 60, 188, 58, 34, KEYBOARD_ACTION + 40 + i);
    lv_obj_set_style_text_font(
        ui.keyboard_buttons[40 + i], &lv_font_montserrat_12, 0);
  }
  ui.keyboard_buttons[45] =
      button(card, "Clear", 254, 30, 50, 26, KEYBOARD_ACTION + 45);
  ui.keyboard_buttons[46] =
      button(card, "Cancel", 248, 3, 56, 24, KEYBOARD_ACTION + 46);
  lv_obj_set_style_text_font(
      ui.keyboard_buttons[45], &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_font(
      ui.keyboard_buttons[46], &lv_font_montserrat_12, 0);
  if (numeric_editor()) {
    for (unsigned i = 0; i < 43; ++i) {
      if (i < 10) {
        unsigned column = i == 9 ? 1 : i % 3;
        lv_obj_set_pos(
            ui.keyboard_buttons[i], 54 + column * 68, 76 + (i / 3) * 27);
        lv_obj_set_size(ui.keyboard_buttons[i], 64, 25);
      } else {
        lv_obj_set_hidden(ui.keyboard_buttons[i], true);
      }
    }
    if (editor == EDIT_TIMEZONE) {
      lv_obj_set_hidden(ui.keyboard_buttons[40], false);
      lv_obj_set_pos(ui.keyboard_buttons[40], 190, 157);
      lv_obj_set_size(ui.keyboard_buttons[40], 64, 25);
    }
    lv_obj_set_pos(ui.keyboard_buttons[43], 40, 188);
    lv_obj_set_size(ui.keyboard_buttons[43], 110, 34);
    lv_obj_set_pos(ui.keyboard_buttons[44], 160, 188);
    lv_obj_set_size(ui.keyboard_buttons[44], 110, 34);
  }
  if (size_editor()) {
    static const char *const units[] = {"Bytes", "KiB", "MiB"};
    for (unsigned i = 0; i < 3; ++i) {
      ui.keyboard_buttons[47 + i] = button(
          card, units[i], 8 + i * 100, 56, 96, 24, KEYBOARD_ACTION + 47 + i);
    }
    lv_obj_set_pos(ui.keyboard_hint, 8, 82);
    for (unsigned i = 0; i < 10; ++i) {
      unsigned column = i == 9 ? 1 : i % 3;
      lv_obj_set_pos(
          ui.keyboard_buttons[i], 54 + column * 68, 100 + (i / 3) * 23);
      lv_obj_set_height(ui.keyboard_buttons[i], 21);
    }
    lv_obj_set_hidden(ui.keyboard_buttons[40], false);
    lv_obj_set_pos(ui.keyboard_buttons[40], 190, 169);
    lv_obj_set_size(ui.keyboard_buttons[40], 64, 21);
    lv_obj_set_pos(ui.keyboard_buttons[43], 40, 196);
    lv_obj_set_pos(ui.keyboard_buttons[44], 160, 196);
    lv_obj_set_height(ui.keyboard_buttons[43], 28);
    lv_obj_set_height(ui.keyboard_buttons[44], 28);
  }
  refresh_keyboard();
}
static void keyboard_input(unsigned key) {
  if (ui.dialog != DIALOG_KEYBOARD || key >= ui.keyboard_count) {
    return;
  }
  ui.keyboard_focus = key;
  size_t length = strlen(ui.keyboard_text);
  if (key >= 47 && size_editor()) {
    uint32_t bytes;
    if (settings_size_parse(ui.keyboard_text, ui.size_unit, &bytes)) {
      ui.size_unit = key - 47;
      settings_size_text(bytes, ui.size_unit, ui.keyboard_text);
    }
    refresh_keyboard();
    return;
  }
  if (key == 46) {
    close_dialog();
    return;
  }
  if (key == 44) {
    if (ui.editor >= EDIT_HOSTNAME) {
      if (!editor_values(&ui.settings_edit)) {
        return;
      }
      close_dialog();
      ui.settings_edit_ready = ui.action != APP_UI_SHUTDOWN;
      if (ui.settings_edit_ready) {
        ui.action = APP_UI_EDIT_SETTINGS;
      }
    } else {
      if (!length) {
        return;
      }
      settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
      ui.keyboard_result.fields =
          ui.keyboard_password ? SETTINGS_PASSWORD : SETTINGS_USERNAME;
      strcpy(ui.keyboard_password ? ui.keyboard_result.password
                                  : ui.keyboard_result.username,
             ui.keyboard_text);
      close_dialog();
      if (ui.action != APP_UI_SHUTDOWN) {
        ui.action = APP_UI_EDIT_LOGIN;
      } else {
        settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
      }
    }
    return;
  }
  if (key == 40 && size_editor()) {
    if (length && length < editor_limit() && !strchr(ui.keyboard_text, '.')) {
      ui.keyboard_text[length] = '.';
      ui.keyboard_text[length + 1] = 0;
    }
  } else if (key == 40 && ui.editor == EDIT_TIMEZONE) {
    if (ui.keyboard_text[0] == '-') {
      memmove(ui.keyboard_text, ui.keyboard_text + 1, length);
    } else if (length < editor_limit()) {
      memmove(ui.keyboard_text + 1, ui.keyboard_text, length + 1);
      ui.keyboard_text[0] = '-';
    }
  } else if (key == 40) {
    ui.keyboard_upper = !ui.keyboard_upper;
  } else if (key == 41) {
    ui.keyboard_symbols = !ui.keyboard_symbols;
  } else if (key == 43 && length) {
    ui.keyboard_text[length - 1] = 0;
  } else if (key == 45) {
    settings_erase(ui.keyboard_text, sizeof(ui.keyboard_text));
  } else if ((key < 40 || key == 42) && length < editor_limit()) {
    char character = key == 42 ? ' ' : keyboard_map()[key];
    if (editor_character(character)) {
      ui.keyboard_text[length] = character;
      ui.keyboard_text[length + 1] = 0;
    }
  }
  refresh_keyboard();
}

// Only the current directory's immediate children have LVGL objects. Their
// count is bounded by the compiled catalogue; closing/changing directories
// releases the list. Browsing never competes for filesystem IPC ownership.
// selected_entry restores the parent row when returning from a subdirectory.
static void open_zone(const char *selected_entry) {
  close_dialog();
  ui.dialog = DIALOG_ZONE;
  ui.overlay = area(ui.screen, 0, 0, 320, 240, true);
  label(ui.overlay,
        12,
        8,
        296,
        &lv_font_montserrat_14,
        ui.zone_prefix[0] ? ui.zone_prefix : "Choose timezone",
        false);
  char selected[96];
  snprintf(selected,
           sizeof(selected),
           "Current: %s",
           ui.settings.values.timezone[0] ? ui.settings.values.timezone
                                          : "fixed UTC offset");
  label(ui.overlay, 12, 30, 296, &lv_font_montserrat_10, selected, false);
  ui.zone_list = area(ui.overlay, 12, 52, 296, 144, false);
  lv_obj_set_scrollable(ui.zone_list, true);
  lv_obj_set_scroll_dir(ui.zone_list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(ui.zone_list, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_scroll_elastic(ui.zone_list, false);
  ui.zone_total = ui.zone_focus = 0;
  size_t prefix = strlen(ui.zone_prefix);
  char previous[64] = "";
  for (size_t i = 0; i < timezone_count(); ++i) {
    const char *name = timezone_name(i);
    if (strncmp(name, ui.zone_prefix, prefix)) {
      continue;
    }
    const char *child = name + prefix, *slash = strchr(child, '/');
    size_t length = slash ? (size_t)(slash - child + 1) : strlen(child);
    char entry[64];
    memcpy(entry, child, length);
    entry[length] = 0;
    if (!length || !strcmp(entry, previous)) {
      continue;
    }
    strcpy(previous, entry);
    unsigned index = ui.zone_total++;
    lv_obj_t *item =
        button(ui.zone_list, entry, 2, index * 28 + 2, 286, 26, ZONE_ENTRY + i);
    lv_obj_set_style_text_font(item, &lv_font_montserrat_12, 0);
    if (selected_entry && !strcmp(entry, selected_entry)) {
      ui.zone_focus = index;
    }
  }
  ui.dialog_buttons[0] =
      button(ui.overlay, "Back", 212, 204, 96, 28, ZONE_BACK);
  refresh_focus();
  if (ui.zone_total) {
    lv_obj_update_layout(ui.zone_list);
    lv_obj_scroll_to_view(lv_obj_get_child(ui.zone_list, ui.zone_focus),
                          LV_ANIM_OFF);
  }
}

static void zone_back(void) {
  size_t length = strlen(ui.zone_prefix);
  if (!length) {
    close_dialog();
    return;
  }
  char selected[64];
  ui.zone_prefix[length - 1] = 0;
  char *slash = strrchr(ui.zone_prefix, '/');
  snprintf(
      selected, sizeof(selected), "%s/", slash ? slash + 1 : ui.zone_prefix);
  if (slash) {
    slash[1] = 0;
  } else {
    ui.zone_prefix[0] = 0;
  }
  open_zone(selected);
}
static void open_count(void) {
  close_dialog();
  ui.dialog = DIALOG_COUNT;
  ui.log_count = ui.settings.values.log_keep_files;
  ui.overlay = area(ui.screen, 0, 0, 320, 240, true);
  label(ui.overlay,
        16,
        16,
        288,
        &lv_font_montserrat_20,
        "Retained log files",
        false);
  char text[32];
  snprintf(text, sizeof(text), "%u files", ui.log_count);
  ui.dialog_body =
      label(ui.overlay, 100, 78, 120, &lv_font_montserrat_20, text, false);
  lv_obj_set_style_text_align(ui.dialog_body, LV_TEXT_ALIGN_CENTER, 0);
  ui.dialog_buttons[0] = button(ui.overlay, "-", 16, 68, 64, 44, COUNT_LESS);
  ui.dialog_buttons[1] = button(ui.overlay, "+", 240, 68, 64, 44, COUNT_MORE);
  label(
      ui.overlay,
      16,
      132,
      288,
      &lv_font_montserrat_12,
      "1-32 files, including the current log.\nDone keeps the edit; B cancels.",
      true);
  ui.dialog_buttons[2] =
      button(ui.overlay, "Cancel", 16, 186, 136, 38, CLOSE_DIALOG);
  ui.dialog_buttons[3] =
      button(ui.overlay, "Done", 168, 186, 136, 38, COUNT_DONE);
  ui.dialog_count = 4;
  ui.dialog_focus = 0;
  enabled(ui.dialog_buttons[0], ui.log_count > 1);
  enabled(ui.dialog_buttons[1], ui.log_count < LOG_FILE_MAX_COUNT);
  refresh_focus();
}
static void open_dialog(UiDialog dialog) {
  close_dialog();
  ui.dialog = dialog;
  ui.dialog_focus = 0;
  /* A full-screen input shield keeps taps from reaching the page below. */
  ui.overlay = area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_color(ui.overlay, lv_color_hex(0x254457), 0);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_40, 0);
  lv_obj_t *card = area(ui.overlay, 8, 8, 304, 224, true);
  const char *title =
      dialog == DIALOG_SERVER ? "Server details" : "Login details";
  label(card, 12, 10, 280, &lv_font_montserrat_20, title, false);
  ui.dialog_viewport = area(card, 12, 44, 280, 116, false);
  lv_obj_set_scrollable(ui.dialog_viewport, true);
  lv_obj_set_scroll_dir(ui.dialog_viewport, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(ui.dialog_viewport, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_width(ui.dialog_viewport, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(ui.dialog_viewport, LV_OPA_60, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(
      ui.dialog_viewport, lv_color_hex(0x6d9bb4), LV_PART_SCROLLBAR);
  lv_obj_t *hint =
      label(card,
            12,
            164,
            280,
            &lv_font_montserrat_14,
            dialog == DIALOG_PASSWORD ? "Hidden after 30 seconds"
                                      : "Up/Down: Scroll / B: Back",
            false);
  lv_obj_set_style_text_color(hint, lv_color_hex(0x597383), 0);
  ui.dialog_body =
      label(ui.dialog_viewport, 0, 0, 268, &lv_font_montserrat_14, "", true);
  lv_obj_set_style_text_line_space(ui.dialog_body, 4, 0);
  ui.dialog_buttons[0] = button(card,
                                "Close",
                                8,
                                184,
                                dialog == DIALOG_LOGIN ? 134 : 288,
                                32,
                                CLOSE_DIALOG);
  ui.dialog_count = 1;
  if (dialog == DIALOG_LOGIN) {
    ui.dialog_buttons[1] =
        button(card, "Show password", 150, 184, 146, 32, APP_UI_REVEAL);
    ui.dialog_count = 2;
  }
  present_dialog();
  refresh_focus();
}
static void present_dialog(void) {
  if (ui.dialog == DIALOG_NONE || ui.dialog == DIALOG_PASSWORD ||
      ui.dialog == DIALOG_KEYBOARD || ui.dialog == DIALOG_COUNT ||
      ui.dialog == DIALOG_ZONE) {
    return;
  }
  static FTP_WORK char details[1200];
  if (ui.dialog == DIALOG_LOGIN) {
    snprintf(details,
             sizeof(details),
             "Username: %s",
             ui.snapshot.username[0] ? ui.snapshot.username : "Not configured");
    enabled(ui.dialog_buttons[1], ui.snapshot.ready);
    if (!ui.snapshot.ready) {
      ui.dialog_focus = 0;
    }
  } else {
    snprintf(details,
             sizeof(details),
             "Folder: %s\n\n%s\n%s\n\n%s",
             ui.snapshot.root,
             ui.snapshot.status,
             ui.snapshot.guidance,
             ui.snapshot.details);
  }
  set_text(ui.dialog_body, details);
}
// LVGL callbacks stage values only; main applies hardware changes in its poll.
static void brightness_changed(lv_event_t *event) {
  if (!ui.settings.available || ui.settings.saving ||
      ui.action == APP_UI_SHUTDOWN) {
    return;
  }
  for (unsigned i = 0; i < ui.button_count; ++i) {
    if (ui.buttons[i] == ui.brightness_slider) {
      ui.focus[ui.page] = i;
      break;
    }
  }
  refresh_focus();
  if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
    return;
  }
  ui.settings_edit = ui.settings.values;
  ui.settings_edit.brightness =
      lv_slider_get_value(lv_event_get_target_obj(event)) / 100.0f;
  ui.settings_edit_ready = true;
  ui.action = APP_UI_EDIT_SETTINGS;
}
static void build_page(void) {
  close_dialog();
  lv_obj_clean(ui.content);
  ui.button_count = 0;
  ui.brightness_slider = NULL;
  ui.caption = ui.address = ui.port = ui.hostname = ui.network = NULL;
  ui.status = ui.permissions = ui.viewport = ui.body = NULL;
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    bool selected = page == ui.page;
    lv_obj_set_style_bg_color(
        ui.tabs[page], lv_color_hex(selected ? 0x178fc5 : 0xf8fbfd), 0);
    lv_obj_set_style_bg_grad_dir(ui.tabs[page], LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_bg_opa(
        ui.tabs[page], selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(
        ui.tabs[page], lv_color_hex(selected ? 0xffffff : 0x405b6c), 0);
  }
  if (ui.page == PAGE_CONNECT) {
    lv_obj_t *card = area(ui.content, 8, 4, 304, 126, true);
    ui.caption = label(
        card, 12, 8, 280, &lv_font_montserrat_14, "Connect using FTP", false);
    lv_obj_set_style_text_color(ui.caption, lv_color_hex(0x597383), 0);
    ui.address = label(card, 12, 29, 188, &lv_font_montserrat_20, "", false);
    ui.port = label(card, 202, 35, 90, &lv_font_montserrat_14, "", false);
    ui.hostname = label(card, 12, 57, 280, &lv_font_montserrat_14, "", false);
    ui.network = label(card, 12, 78, 280, &lv_font_montserrat_14, "", false);
    page_button("Login details", 8, 136, OPEN_LOGIN);
    page_button("Allow changes", 164, 136, APP_UI_UNLOCK);
  } else if (ui.page == PAGE_TRANSFERS) {
    lv_obj_t *card = area(ui.content, 8, 4, 304, 162, true);
    label(card, 12, 10, 280, &lv_font_montserrat_16, "File transfers", false);
    ui.viewport = area(card, 12, 36, 280, 114, false);
    lv_obj_set_scrollable(ui.viewport, true);
    lv_obj_set_scroll_dir(ui.viewport, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(ui.viewport, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(ui.viewport, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(ui.viewport, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(
        ui.viewport, lv_color_hex(0x6d9bb4), LV_PART_SCROLLBAR);
    ui.body = label(ui.viewport, 0, 0, 268, &lv_font_montserrat_14, "", true);
    lv_obj_set_style_text_line_space(ui.body, 4, 0);
  } else if (ui.page == PAGE_SETTINGS) {
    static const char *const sections[] = {"Screen", "FTP", "Files", "Logs"};
    for (unsigned i = 0; i < 4; ++i) {
      lv_obj_t *section = button(
          ui.content, sections[i], 8 + i * 77, 2, 73, 26, SETTINGS_SCREEN + i);
      ui.buttons[ui.button_count++] = section;
      lv_obj_set_style_text_font(section, &lv_font_montserrat_12, 0);
      lv_obj_set_style_bg_color(
          section,
          lv_color_hex(i == ui.settings_page ? 0xc8eafa : 0xf8fbfd),
          0);
    }
    if (ui.settings_page == 0) {
      lv_obj_t *card = area(ui.content, 8, 34, 304, 48, true);
      ui.caption = label(card, 12, 8, 280, &lv_font_montserrat_12, "", false);
      ui.brightness_slider = lv_slider_create(card);
      lv_obj_set_pos(ui.brightness_slider, 16, 34);
      lv_obj_set_size(ui.brightness_slider, 272, 6);
      lv_slider_set_range(ui.brightness_slider, 0, 100);
      // This port omits LVGL themes, so all slider parts need explicit opacity.
      lv_obj_set_style_bg_opa(ui.brightness_slider, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(
          ui.brightness_slider, LV_OPA_COVER, LV_PART_INDICATOR);
      lv_obj_set_style_bg_opa(ui.brightness_slider, LV_OPA_COVER, LV_PART_KNOB);
      lv_obj_set_style_radius(
          ui.brightness_slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
      lv_obj_set_style_radius(
          ui.brightness_slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
      lv_obj_set_style_radius(
          ui.brightness_slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
      lv_obj_set_style_bg_color(
          ui.brightness_slider, lv_color_hex(0xd5e5ee), LV_PART_MAIN);
      lv_obj_set_style_bg_color(
          ui.brightness_slider, lv_color_hex(0x159bd1), LV_PART_INDICATOR);
      lv_obj_set_style_bg_color(
          ui.brightness_slider, lv_color_hex(0x178fc5), LV_PART_KNOB);
      lv_obj_set_style_pad_all(ui.brightness_slider, 5, LV_PART_KNOB);
      lv_obj_add_event_cb(ui.brightness_slider,
                          brightness_changed,
                          LV_EVENT_VALUE_CHANGED,
                          NULL);
      lv_obj_add_event_cb(
          ui.brightness_slider, brightness_changed, LV_EVENT_PRESSED, NULL);
      lv_obj_set_style_outline_width(
          ui.brightness_slider, 2, LV_PART_KNOB | LV_STATE_FOCUSED);
      lv_obj_set_style_outline_pad(
          ui.brightness_slider, 2, LV_PART_KNOB | LV_STATE_FOCUSED);
      lv_obj_set_style_outline_color(ui.brightness_slider,
                                     lv_color_hex(0x08638f),
                                     LV_PART_KNOB | LV_STATE_FOCUSED);
      ui.buttons[ui.button_count++] = ui.brightness_slider;
      page_button("", 8, 90, APP_UI_DISPLAY_LEVEL);
      page_button("Timezone...", 164, 90, EDIT_TIMEZONE);
    } else if (ui.settings_page == 1 && ui.ftp_subpage == 1) {
      page_button("", 8, 34, EDIT_PASSIVE_FIRST);
      page_button("", 164, 34, EDIT_PASSIVE_LAST);
      label(ui.content,
            12,
            103,
            296,
            &lv_font_montserrat_10,
            "Save checks range and sessions.\nB: Back to FTP settings.",
            true);
    } else if (ui.settings_page == 1 && ui.ftp_subpage == 2) {
      ui.caption =
          label(ui.content, 12, 36, 296, &lv_font_montserrat_14, "", false);
      page_button("Username...", 8, 66, EDIT_USERNAME);
      page_button("Password...", 164, 66, EDIT_PASSWORD);
      label(ui.content,
            12,
            103,
            296,
            &lv_font_montserrat_10,
            "Password is never displayed here.\nB: Back to FTP settings.",
            true);
    } else if (ui.settings_page == 1) {
      page_button("Login...", 8, 34, SETTINGS_LOGIN);
      page_button("", 164, 34, EDIT_HOSTNAME);
      page_button("", 8, 66, EDIT_PORT);
      page_button("", 164, 66, EDIT_SESSIONS);
      page_button("Data ports...", 8, 98, SETTINGS_PORTS);
    } else if (ui.settings_page == 2) {
      label(ui.content,
            12,
            38,
            296,
            &lv_font_montserrat_14,
            "The whole SD card is shared.",
            false);
      page_button("", 8, 66, APP_UI_WRITE_PROTECT);
      page_button("", 164, 66, APP_UI_UPLOAD_MODE);
      label(ui.content,
            12,
            101,
            296,
            &lv_font_montserrat_10,
            "Protection off: writes are always allowed.\nSave, then restart to "
            "apply.",
            true);
    } else {
      page_button("", 8, 34, APP_UI_FILE_TOGGLE);
      page_button("", 164, 34, APP_UI_FILE_LEVEL);
      page_button("", 8, 66, EDIT_LOG_SIZE);
      page_button("", 164, 66, EDIT_LOG_COUNT);
      page_button("", 8, 98, EDIT_SCROLLBACK);
      label(ui.content,
            168,
            103,
            140,
            &lv_font_montserrat_10,
            "Storage changes:\nsave, then restart.",
            true);
    }
    ui.status =
        label(ui.content, 12, 130, 146, &lv_font_montserrat_10, "", true);
    page_button("Save settings", 164, 134, APP_UI_SAVE_SETTINGS);
  } else {
    lv_obj_t *card = area(ui.content, 8, 4, 304, 56, true);
    ui.status = label(card, 12, 8, 280, &lv_font_montserrat_16, "", false);
    ui.permissions =
        label(card, 12, 30, 280, &lv_font_montserrat_14, "", false);
    page_button("Server details", 8, 70, OPEN_SERVER);
    page_button("Diagnostics", 164, 70, APP_UI_DIAGNOSTICS);
    page_button("Power off", 164, 122, APP_UI_SHUTDOWN);
    lv_obj_set_style_text_color(ui.buttons[2], lv_color_hex(0x9c4545), 0);
  }
  present_page();
  refresh_focus();
}
static void clicked(lv_event_t *event) {
  lv_obj_t *target = lv_event_get_target_obj(event);
  if (lv_obj_has_state(target, LV_STATE_DISABLED)) {
    return;
  }
  unsigned action = (unsigned)(uintptr_t)lv_event_get_user_data(event);
  if (action >= KEYBOARD_ACTION &&
      action < KEYBOARD_ACTION + ui.keyboard_count) {
    keyboard_input(action - KEYBOARD_ACTION);
    return;
  }
  // If another UI action supersedes an unconsumed edit, retain no secret.
  settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
  ui.settings_edit_ready = false;
  if (ui.action == APP_UI_EDIT_LOGIN || ui.action == APP_UI_EDIT_SETTINGS) {
    ui.action = APP_UI_NONE;
  }
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    if (target == ui.tabs[page]) {
      if (ui.page != page) {
        ui.page = (UiPage)page;
        build_page();
      }
      return;
    }
  }
  for (unsigned i = 0; i < ui.button_count; ++i) {
    if (target == ui.buttons[i]) {
      ui.focus[ui.page] = i;
    }
  }
  if (action == APP_UI_UNLOCK && ui.snapshot.writes_allowed) {
    action = APP_UI_LOCK;
  }
  if (action >= SETTINGS_SCREEN && action <= SETTINGS_LOG) {
    ui.settings_page = action - SETTINGS_SCREEN;
    ui.ftp_subpage = 0;
    build_page();
  } else if (action == SETTINGS_PORTS) {
    ui.ftp_subpage = 1;
    build_page();
  } else if (action == SETTINGS_LOGIN) {
    ui.ftp_subpage = 2;
    build_page();
  } else if (action == EDIT_TIMEZONE) {
    ui.zone_prefix[0] = 0;
    open_zone(NULL);
  } else if (ui.dialog == DIALOG_ZONE && action >= ZONE_ENTRY &&
             action - ZONE_ENTRY < timezone_count()) {
    const char *name = timezone_name(action - ZONE_ENTRY);
    size_t prefix = strlen(ui.zone_prefix);
    const char *slash = strchr(name + prefix, '/');
    size_t length = slash ? (size_t)(slash - name + 1) : strlen(name);
    if (length < sizeof(ui.zone_prefix)) {
      memcpy(ui.zone_prefix, name, length);
      ui.zone_prefix[length] = 0;
      if (slash) {
        open_zone(NULL);
      } else if (timezone_name_valid(ui.zone_prefix)) {
        ui.settings_edit = ui.settings.values;
        memset(ui.settings_edit.timezone, 0, sizeof(ui.settings_edit.timezone));
        strcpy(ui.settings_edit.timezone, ui.zone_prefix);
        ui.settings_edit_ready = true;
        ui.action = APP_UI_EDIT_SETTINGS;
        close_dialog();
      }
    }
  } else if (action == ZONE_BACK) {
    zone_back();
  } else if (action == EDIT_LOG_COUNT) {
    open_count();
  } else if (action == COUNT_LESS || action == COUNT_MORE) {
    if (action == COUNT_LESS && ui.log_count > 1) {
      --ui.log_count;
    }
    if (action == COUNT_MORE && ui.log_count < LOG_FILE_MAX_COUNT) {
      ++ui.log_count;
    }
    char count[32];
    snprintf(count, sizeof(count), "%u files", ui.log_count);
    set_text(ui.dialog_body, count);
    enabled(ui.dialog_buttons[0], ui.log_count > 1);
    enabled(ui.dialog_buttons[1], ui.log_count < LOG_FILE_MAX_COUNT);
  } else if (action == COUNT_DONE) {
    ui.settings_edit = ui.settings.values;
    ui.settings_edit.log_keep_files = ui.log_count;
    ui.settings_edit_ready = true;
    ui.action = APP_UI_EDIT_SETTINGS;
    close_dialog();
  } else if (action >= EDIT_USERNAME && action <= EDIT_PASSIVE_LAST) {
    open_keyboard(action);
  } else if (action == OPEN_LOGIN) {
    open_dialog(DIALOG_LOGIN);
  } else if (action == OPEN_SERVER) {
    open_dialog(DIALOG_SERVER);
  } else if (action == CLOSE_DIALOG) {
    close_dialog();
  } else {
    // A later event cannot replace a queued shutdown with an unlock.
    if (ui.action != APP_UI_SHUTDOWN) {
      ui.action = (AppUiAction)action;
    }
  }
  refresh_focus();
}
static void present_page(void) {
  char text[192];
  set_text(ui.badge,
           ui.logs             ? "Log controls"
           : ui.snapshot.ready ? "Online"
                               : "Offline");
  lv_obj_set_style_text_color(ui.badge,
                              lv_color_hex(ui.logs             ? 0x087bb4
                                           : ui.snapshot.ready ? 0x267353
                                                               : 0x597383),
                              0);
  if (ui.page == PAGE_CONNECT) {
    set_text(ui.caption,
             ui.snapshot.ready ? "Connect using FTP" : "Connection status");
    lv_obj_set_width(ui.address, ui.snapshot.ready ? 188 : 280);
    lv_obj_set_style_text_font(
        ui.address,
        ui.snapshot.ready ? &lv_font_montserrat_20 : &lv_font_montserrat_16,
        0);
    set_text(ui.address,
             ui.snapshot.ready ? ui.snapshot.address : ui.snapshot.status);
    lv_obj_set_hidden(ui.port, !ui.snapshot.ready);
    lv_obj_set_height(ui.hostname, ui.snapshot.ready ? 18 : 38);
    lv_label_set_long_mode(
        ui.hostname,
        ui.snapshot.ready ? LV_LABEL_LONG_MODE_DOTS : LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_y(ui.network, ui.snapshot.ready ? 78 : 100);
    snprintf(text, sizeof(text), "Port %u", ui.snapshot.port);
    set_text(ui.port, text);
    set_text(ui.hostname,
             ui.snapshot.ready ? ui.snapshot.hostname : ui.snapshot.guidance);
    snprintf(text,
             sizeof(text),
             "Wi-Fi  %s",
             ui.snapshot.network[0] ? ui.snapshot.network : "Not selected");
    set_text(ui.network, text);
    button_text(ui.buttons[1],
                ui.snapshot.always_writable     ? "Writes allowed"
                : ui.snapshot.writes_allowed    ? "Protect files"
                : ui.snapshot.writes_configured ? "Allow changes"
                                                : "Read only");
    enabled(ui.buttons[1],
            ui.snapshot.ready && ui.snapshot.writes_configured &&
                !ui.snapshot.always_writable);
  } else if (ui.page == PAGE_TRANSFERS) {
    const char *activity = ui.snapshot.activity;
    set_text(ui.body,
             !activity[0] || !strcmp(activity, "Waiting for a client")
                 ? (ui.snapshot.ready ? "Connect an FTP client to this "
                                        "device.\n\nTransfers will appear here."
                                      : "The server is offline.\n\nReturn to "
                                        "Connect for status and next steps.")
                 : activity);
  } else if (ui.page == PAGE_SETTINGS) {
    static const char *const names[] = {"Error", "Warn", "Info", "Debug"};
    if (ui.settings_page == 0) {
      unsigned percent =
          (unsigned)(ui.settings.values.brightness * 100.0f + 0.5f);
      snprintf(text, sizeof(text), "Brightness %u%%", percent);
      set_text(ui.caption,
               ui.settings.available ? text : "Brightness unavailable");
      lv_slider_set_value(ui.brightness_slider, percent, LV_ANIM_OFF);
      enabled(ui.brightness_slider,
              ui.settings.available && !ui.settings.saving);
      snprintf(text,
               sizeof(text),
               "Display: %s",
               names[ui.settings.values.display_level & 3]);
      button_text(ui.buttons[5], text);
    } else if (ui.settings_page == 1 && ui.ftp_subpage == 1) {
      snprintf(text,
               sizeof(text),
               "First: %lu",
               (unsigned long)ui.settings.values.passive_first);
      button_text(ui.buttons[4], text);
      snprintf(text,
               sizeof(text),
               "Last: %lu",
               (unsigned long)ui.settings.values.passive_last);
      button_text(ui.buttons[5], text);
    } else if (ui.settings_page == 1 && ui.ftp_subpage == 2) {
      snprintf(
          text,
          sizeof(text),
          "Username: %s",
          ui.settings.username[0] ? ui.settings.username : "Not configured");
      set_text(ui.caption, text);
    } else if (ui.settings_page == 1) {
      snprintf(text,
               sizeof(text),
               "Name: %s",
               ui.settings.values.mdns_hostname[0]
                   ? ui.settings.values.mdns_hostname
                   : "Off");
      button_text(ui.buttons[5], text);
      lv_obj_t *caption = lv_obj_get_child(ui.buttons[5], 0);
      lv_obj_set_width(caption, 132);
      lv_label_set_long_mode(caption, LV_LABEL_LONG_DOT);
      lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
      snprintf(text,
               sizeof(text),
               "Port: %lu",
               (unsigned long)ui.settings.values.port);
      button_text(ui.buttons[6], text);
      snprintf(text,
               sizeof(text),
               "Sessions: %lu",
               (unsigned long)ui.settings.values.max_sessions);
      button_text(ui.buttons[7], text);
    } else if (ui.settings_page == 2) {
      button_text(ui.buttons[4],
                  ui.settings.values.write_protect ? "Protection: On"
                                                   : "Protection: Off");
      button_text(ui.buttons[5],
                  ui.settings.values.direct_uploads ? "Upload: Direct"
                                                    : "Upload: Staged");
    } else {
      button_text(
          ui.buttons[4],
          ui.settings.values.log_file ? "File log: On" : "File log: Off");
      snprintf(text,
               sizeof(text),
               "Level: %s",
               names[ui.settings.values.file_level & 3]);
      button_text(ui.buttons[5], text);
      uint32_t bytes = ui.settings.values.log_file_max_bytes;
      snprintf(
          text,
          sizeof(text),
          "Size: %lu.%lu %s",
          (unsigned long)(bytes >= 1048576 ? bytes / 1048576 : bytes / 1024),
          (unsigned long)(bytes >= 1048576 ? (bytes % 1048576) * 10 / 1048576
                                           : (bytes % 1024) * 10 / 1024),
          bytes >= 1048576 ? "MiB" : "KiB");
      button_text(ui.buttons[6], text);
      snprintf(text,
               sizeof(text),
               "Keep: %lu files",
               (unsigned long)ui.settings.values.log_keep_files);
      button_text(ui.buttons[7], text);
      snprintf(text,
               sizeof(text),
               "History: %lu KiB",
               (unsigned long)(ui.settings.values.scrollback_bytes / 1024));
      button_text(ui.buttons[8], text);
    }
    set_text(ui.status,
             ui.settings.available ? ui.settings.status
                                   : "Waiting for configuration.");
    unsigned save = ui.button_count - 1;
    button_text(ui.buttons[save],
                ui.settings.saving ? "Saving..." : "Save settings");
    for (unsigned i = 0; i < ui.button_count; ++i) {
      enabled(ui.buttons[i], ui.settings.available && !ui.settings.saving);
    }
    enabled(ui.buttons[save],
            ui.settings.available && !ui.settings.saving && ui.settings.dirty);
  } else {
    set_text(ui.status, ui.snapshot.status);
    set_text(ui.permissions,
             ui.snapshot.writes_allowed      ? "File changes are allowed"
             : ui.snapshot.writes_configured ? "Files protected until unlocked"
                                             : "Read-only access");
  }
}
bool app_ui_init(AppUiFlush flush, uint32_t (*milliseconds)(void)) {
  if (!flush || !milliseconds || ui.initialized) {
    return false;
  }
  void *buffer = malloc(320 * 24 * 2);
  if (!buffer) {
    return false;
  }
  ui.flush = flush;
  lv_init();
  lv_tick_set_cb(milliseconds);
  lv_display_t *display = lv_display_create(320, 240);
  if (!display) {
    free(buffer);
    return false;
  }
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(
      display, buffer, NULL, 320 * 24 * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, flush_pixels);
  lv_indev_t *input = lv_indev_create();
  lv_indev_set_display(input, display);
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input, touch_read);
  ui.screen = lv_screen_active();
  lv_obj_set_style_bg_color(ui.screen, lv_color_hex(0xeaf1f6), 0);
  lv_obj_set_style_bg_opa(ui.screen, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(ui.screen, lv_color_hex(0x263e50), 0);
  lv_obj_set_style_text_font(ui.screen, &lv_font_montserrat_16, 0);
  lv_obj_set_scrollable(ui.screen, false);
  label(ui.screen, 12, 5, 160, &lv_font_montserrat_16, "firmftp", false);
  ui.badge = label(ui.screen, 190, 6, 118, &lv_font_montserrat_14, "", false);
  lv_obj_set_style_text_align(ui.badge, LV_TEXT_ALIGN_RIGHT, 0);
  ui.content = area(ui.screen, 0, 28, 320, 174, false);
  // Navigation is one inset pill track, distinct from raised action buttons.
  lv_obj_t *tab_bar = area(ui.screen, 8, 202, 304, 34, false);
  lv_obj_set_style_radius(tab_bar, 17, 0);
  lv_obj_set_style_bg_color(tab_bar, lv_color_hex(0xdce7ee), 0);
  lv_obj_set_style_bg_opa(tab_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(tab_bar, 1, 0);
  lv_obj_set_style_border_color(tab_bar, lv_color_hex(0xc4d5e0), 0);
  const char *tabs[] = {"Connect", "Transfers", "Server", "Settings"};
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    ui.tabs[page] =
        button(tab_bar, tabs[page], 2 + page * 75, 2, 74, 28, APP_UI_NONE);
    lv_obj_set_style_text_font(ui.tabs[page], &lv_font_montserrat_12, 0);
    lv_obj_set_style_radius(ui.tabs[page], 14, 0);
    lv_obj_set_style_border_width(ui.tabs[page], 0, 0);
    lv_obj_set_style_shadow_width(ui.tabs[page], 0, 0);
  }
  ui.initialized = true;
  strcpy(ui.snapshot.status, "Starting...");
  strcpy(ui.snapshot.guidance,
         "Preparing Wi-Fi and the SD card.\nSTART: Shut down");
  build_page();
  return true;
}
void app_ui_present(const AppUiSnapshot *snapshot) {
  if (!ui.initialized || !snapshot) {
    return;
  }
  if (snapshot != &ui.snapshot) {
    ui.snapshot = *snapshot;
  }
  if (!snapshot->ready && ui.dialog == DIALOG_PASSWORD) {
    close_dialog();
  }
  present_page();
  present_dialog();
  refresh_focus();
}
// Select a visible, enabled control in the requested direction. Prefer the
// same row/column, then the nearest forward control. Edges never wrap around
// to an unrelated (possibly destructive) action.
static unsigned directional_focus(lv_obj_t *const *buttons,
                                  unsigned count,
                                  unsigned current,
                                  uint32_t direction) {
  if (!count) {
    return current;
  }
  lv_obj_update_layout(ui.screen);
  lv_area_t origin;
  lv_obj_get_coords(buttons[current], &origin);
  int center_x = (origin.x1 + origin.x2) / 2;
  int center_y = (origin.y1 + origin.y2) / 2;
  unsigned best = current;
  int best_side = INT32_MAX, best_forward = INT32_MAX;
  for (unsigned candidate = 0; candidate < count; ++candidate) {
    if (candidate == current ||
        lv_obj_has_state(buttons[candidate], LV_STATE_DISABLED) ||
        lv_obj_is_hidden(buttons[candidate])) {
      continue;
    }
    lv_area_t bounds;
    lv_obj_get_coords(buttons[candidate], &bounds);
    int dx = (bounds.x1 + bounds.x2) / 2 - center_x;
    int dy = (bounds.y1 + bounds.y2) / 2 - center_y;
    bool horizontal = direction == KEY_LEFT || direction == KEY_RIGHT;
    int forward = horizontal ? dx : dy;
    if (direction == KEY_LEFT || direction == KEY_UP) {
      forward = -forward;
    }
    int side = abs(horizontal ? dy : dx);
    if (!horizontal && (buttons[current] == ui.brightness_slider ||
                        buttons[candidate] == ui.brightness_slider)) {
      // The slider spans the row: enter/leave it through the nearest row of
      // controls rather than skipping it for a button with a closer center.
      side = 0;
    }
    if (forward > 0 &&
        (side < best_side || (side == best_side && forward < best_forward))) {
      best = candidate;
      best_side = side;
      best_forward = forward;
    }
  }
  return best;
}

void app_ui_poll(uint32_t held, uint32_t down, uint32_t milliseconds) {
  if (!ui.initialized) {
    return;
  }
  ui.now = milliseconds;
  bool back = (down & KEY_BACK) != 0;
  if (back && ui.dialog == DIALOG_ZONE && !(held & KEY_SHUTDOWN)) {
    zone_back();
    back = false;
  }
  if (back && ui.dialog == DIALOG_NONE && ui.page == PAGE_SETTINGS &&
      ui.ftp_subpage) {
    ui.ftp_subpage = 0;
    build_page();
  }
  if ((held & KEY_SHUTDOWN) || back) {
    close_dialog();
    settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
  }
  if (down & KEY_FOCUS) {
    close_dialog();
    settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
    ui.logs = !ui.logs;
    app_ui_log_focus(ui.logs);
    present_page();
    refresh_focus();
  }
  const uint32_t directions = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT;
  uint32_t direction = held & directions;
  if (!direction || (direction & (direction - 1))) {
    ui.repeat_key = 0;
    down &= ~directions;
  } else if (direction != ui.repeat_key) {
    ui.repeat_key = direction;
    ui.repeat_at = milliseconds + 400;
  } else if ((int32_t)(milliseconds - ui.repeat_at) >= 0) {
    down |= direction;
    ui.repeat_at = milliseconds + 90;
  }
  uint32_t shoulders = held & (KEY_PREVIOUS_TAB | KEY_NEXT_TAB);
  bool change_tab =
      (shoulders == KEY_PREVIOUS_TAB || shoulders == KEY_NEXT_TAB) &&
      (down & shoulders);
  if (held & KEY_SHUTDOWN) {
    // Main owns shutdown. Do not enqueue a competing UI action.
  } else if (change_tab) {
    close_dialog();
    settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
    ui.logs = false;
    app_ui_log_focus(false);
    unsigned step = shoulders == KEY_NEXT_TAB ? 1 : PAGE_COUNT - 1;
    ui.page = (UiPage)((ui.page + step) % PAGE_COUNT);
    build_page();
    ui.repeat_key = 0;
  } else if (!ui.logs && !back) {
    if (ui.dialog == DIALOG_KEYBOARD) {
      if (down & directions) {
        ui.keyboard_focus = directional_focus(ui.keyboard_buttons,
                                              ui.keyboard_count,
                                              ui.keyboard_focus,
                                              direction);
      }
      refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(
            ui.keyboard_buttons[ui.keyboard_focus], LV_EVENT_CLICKED, NULL);
      }
    } else if (ui.dialog == DIALOG_ZONE) {
      // Use catalogue order, not screen coordinates: clipped rows must remain
      // reachable. Scroll only on directional input so touch drags stay put.
      if (down & (KEY_UP | KEY_DOWN)) {
        if (direction == KEY_UP && ui.zone_focus) {
          --ui.zone_focus;
        } else if (direction == KEY_DOWN && ui.zone_focus < ui.zone_total) {
          ++ui.zone_focus;
        }
        if (ui.zone_focus < ui.zone_total) {
          lv_obj_scroll_to_view(lv_obj_get_child(ui.zone_list, ui.zone_focus),
                                LV_ANIM_OFF);
        }
      }
      refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_t *item = ui.zone_focus < ui.zone_total
                             ? lv_obj_get_child(ui.zone_list, ui.zone_focus)
                             : ui.dialog_buttons[0];
        lv_obj_send_event(item, LV_EVENT_CLICKED, NULL);
      }
    } else if (ui.dialog == DIALOG_COUNT) {
      if (down & directions) {
        ui.dialog_focus = directional_focus(
            ui.dialog_buttons, ui.dialog_count, ui.dialog_focus, direction);
      }
      refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(
            ui.dialog_buttons[ui.dialog_focus], LV_EVENT_CLICKED, NULL);
      }
    } else if (ui.dialog != DIALOG_NONE) {
      if (down & (KEY_UP | KEY_DOWN)) {
        lv_obj_scroll_by_bounded(
            ui.dialog_viewport, 0, (down & KEY_UP) ? 32 : -32, LV_ANIM_OFF);
      } else if (down & (KEY_LEFT | KEY_RIGHT)) {
        ui.dialog_focus = directional_focus(
            ui.dialog_buttons, ui.dialog_count, ui.dialog_focus, direction);
      }
      refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(
            ui.dialog_buttons[ui.dialog_focus], LV_EVENT_CLICKED, NULL);
      }
    } else if (ui.page == PAGE_TRANSFERS) {
      if (down & (KEY_UP | KEY_DOWN)) {
        lv_obj_scroll_by_bounded(
            ui.viewport, 0, (down & KEY_UP) ? 28 : -28, LV_ANIM_OFF);
      }
    } else {
      if (down & directions) {
        lv_obj_t *focused = ui.buttons[ui.focus[ui.page]];
        if (focused == ui.brightness_slider &&
            !lv_obj_has_state(focused, LV_STATE_DISABLED) &&
            (direction == KEY_LEFT || direction == KEY_RIGHT)) {
          // Horizontal input edits the focused slider; vertical input leaves
          // it. The shared repeat timer also handles held brightness
          // adjustments.
          int32_t previous = lv_slider_get_value(focused);
          int32_t value = previous + (direction == KEY_RIGHT ? 1 : -1);
          lv_slider_set_value(focused, value, LV_ANIM_OFF);
          if (lv_slider_get_value(focused) != previous) {
            lv_obj_send_event(focused, LV_EVENT_VALUE_CHANGED, NULL);
          }
        } else {
          ui.focus[ui.page] = directional_focus(
              ui.buttons, ui.button_count, ui.focus[ui.page], direction);
        }
      }
      refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(
            ui.buttons[ui.focus[ui.page]], LV_EVENT_CLICKED, NULL);
      }
    }
  }
  if (ui.dialog == DIALOG_PASSWORD &&
      (uint32_t)(milliseconds - ui.revealed) >= 30000) {
    close_dialog();
  }
  if ((uint32_t)(milliseconds - ui.rendered) >= 33) {
    ui.rendered = milliseconds;
    lv_timer_handler();
  }
}
bool app_ui_logs_focused(void) {
  return !ui.initialized || ui.logs;
}
AppUiAction app_ui_action(void) {
  AppUiAction action = ui.action;
  ui.action = APP_UI_NONE;
  return action;
}
void app_ui_password(const char *password) {
  if (!ui.initialized || !ui.snapshot.ready || !password) {
    return;
  }
  open_dialog(DIALOG_PASSWORD);
  snprintf(ui.secret,
           sizeof(ui.secret),
           "Username: %s\n\nPassword: %.64s",
           ui.snapshot.username[0] ? ui.snapshot.username : "Not configured",
           password);
  ui.revealed = ui.now;
  lv_obj_set_style_text_font(ui.dialog_body, &lv_font_montserrat_16, 0);
  lv_label_set_text_static(ui.dialog_body, ui.secret);
}
void app_ui_touch(bool pressed, unsigned x, unsigned y) {
  ui.touching = pressed;
  ui.touch_x = x > 319 ? 319 : x;
  ui.touch_y = y > 239 ? 239 : y;
  if (pressed && ui.initialized && ui.logs) {
    ui.logs = false;
    app_ui_log_focus(false);
    present_page();
    refresh_focus();
  }
}

void app_ui_settings_present(const AppUiSettings *settings) {
  if (!ui.initialized || !settings) {
    return;
  }
  ui.settings = *settings;
  if (ui.page == PAGE_SETTINGS) {
    present_page();
    refresh_focus();
  }
}

bool app_ui_take_login(SettingsLogin *login) {
  if (!login || !ui.keyboard_result.fields) {
    return false;
  }
  *login = ui.keyboard_result;
  settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
  return true;
}

bool app_ui_take_settings(SettingsValues *values) {
  if (!values || !ui.settings_edit_ready) {
    return false;
  }
  *values = ui.settings_edit;
  ui.settings_edit_ready = false;
  return true;
}
