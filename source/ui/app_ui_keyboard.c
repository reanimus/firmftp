/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include "hostname.h"
#include <string.h>
#include <stdio.h>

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
static void ui_keyboard_refresh(void) {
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
  // Password bytes never enter LVGL ui_label storage or its layout caches.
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
  ui_set_text(ui.keyboard_hint, guidance);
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
    ui_set_text(ui.keyboard_hint, hint);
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
    ui_button_text(ui.keyboard_buttons[i], caption);
    ui_enabled(ui.keyboard_buttons[i], editor_character(map[i]));
  }
  ui_button_text(ui.keyboard_buttons[40],
                 size_editor()                ? "."
                 : ui.editor == EDIT_TIMEZONE ? "+/-"
                 : ui.keyboard_upper          ? "Lower"
                                              : "Shift");
  ui_button_text(ui.keyboard_buttons[41],
                 ui.keyboard_symbols ? "ABC" : "Symbols");
  ui_enabled(ui.keyboard_buttons[40], !ui.keyboard_symbols);
  ui_enabled(ui.keyboard_buttons[42], ui.editor != EDIT_HOSTNAME);
  SettingsValues candidate;
  ui_enabled(
      ui.keyboard_buttons[44],
      ui.editor >= EDIT_HOSTNAME ? editor_values(&candidate) : length != 0);
  ui_refresh_focus();
}
void ui_keyboard_open(unsigned editor) {
  ui_close_dialog();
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
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_color(ui.overlay, lv_color_hex(0xeaf1f6), 0);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_COVER, 0);
  lv_obj_t *card = ui_area(ui.overlay, 4, 4, 312, 232, true);
  ui_label(card,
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
      ui_label(card, 8, 32, 242, &lv_font_montserrat_14, "", false);
  ui.keyboard_hint =
      ui_label(card, 8, 58, 296, &lv_font_montserrat_10, "", false);
  for (unsigned i = 0; i < 40; ++i) {
    ui.keyboard_buttons[i] = ui_button(card,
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
    ui.keyboard_buttons[40 + i] = ui_button(
        card, captions[i], 6 + i * 60, 188, 58, 34, KEYBOARD_ACTION + 40 + i);
    lv_obj_set_style_text_font(
        ui.keyboard_buttons[40 + i], &lv_font_montserrat_12, 0);
  }
  ui.keyboard_buttons[45] =
      ui_button(card, "Clear", 254, 30, 50, 26, KEYBOARD_ACTION + 45);
  ui.keyboard_buttons[46] =
      ui_button(card, "Cancel", 248, 3, 56, 24, KEYBOARD_ACTION + 46);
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
      ui.keyboard_buttons[47 + i] = ui_button(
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
  ui_keyboard_refresh();
}
void ui_keyboard_input(unsigned key) {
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
    ui_keyboard_refresh();
    return;
  }
  if (key == 46) {
    ui_close_dialog();
    return;
  }
  if (key == 44) {
    if (ui.editor >= EDIT_HOSTNAME) {
      if (!editor_values(&ui.settings_edit)) {
        return;
      }
      ui_close_dialog();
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
      ui_close_dialog();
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
  ui_keyboard_refresh();
}
