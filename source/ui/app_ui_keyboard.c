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
    case EDIT_ZONE_SEARCH:
      return 63;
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
    if (!settings_number(ui.keyboard_text, 1, 65535, &values->port)) {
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
    if (!settings_number(ui.keyboard_text, 1, 65535, port)) {
      return false;
    }
  }
  return settings_values_valid(values);
}

// Character actions are separate from editor commands, so every printable
// ASCII symbol remains available without changing command identities.
enum {
  KEY_CHARACTER = 100
};
static const char *keyboard_map(void) {
  if (numeric_editor()) {
    return "1234567890";
  }
  if (ui.keyboard_symbols) {
    return "1234567890"
           "!@#$%^&*()"
           "-_=+[]{}\\|"
           ";:'\",.<>/?`~";
  }
  return ui.keyboard_upper ? "QWERTYUIOPASDFGHJKLZXCVBNM"
                           : "qwertyuiopasdfghjklzxcvbnm";
}
// Maps contain key legends only, never edited text. They outlive the widget.
static char key_letters[42][2];
static const char *key_map[72];
static lv_buttonmatrix_ctrl_t key_controls[64];
static unsigned key_actions[64], key_count, map_count;
static void add_key(const char *caption, unsigned action, bool enabled) {
  key_map[map_count++] = caption;
  key_actions[key_count] = action;
  key_controls[key_count++] = 1 | LV_BUTTONMATRIX_CTRL_NO_REPEAT |
                              (enabled ? 0 : LV_BUTTONMATRIX_CTRL_DISABLED);
}
static void wide_key(const char *caption,
                     unsigned action,
                     unsigned width,
                     bool enabled) {
  add_key(caption, action, enabled);
  key_controls[key_count - 1] += width - 1;
}
static void letter_key(unsigned index, unsigned width) {
  key_letters[index][0] = keyboard_map()[index];
  wide_key(key_letters[index],
           KEY_CHARACTER + index,
           width,
           editor_character(key_letters[index][0]));
}
static void keyboard_layout(void) {
  unsigned selected = lv_keyboard_get_selected_button(ui.keyboard);
  key_count = map_count = 0;
  if (!numeric_editor() && !ui.keyboard_symbols) {
    // Twenty width units per row: full-width QWERTY, a half-key inset for
    // ASDF, then wider Shift/Backspace keys surrounding ZXCV. Hidden spacers
    // reserve geometry but cannot receive touches or directional focus.
    for (unsigned i = 0; i < 10; ++i) {
      letter_key(i, 2);
    }
    key_map[map_count++] = "\n";
    add_key(" ", 0, false);
    key_controls[key_count - 1] |= LV_BUTTONMATRIX_CTRL_HIDDEN;
    for (unsigned i = 10; i < 19; ++i) {
      letter_key(i, 2);
    }
    add_key(" ", 0, false);
    key_controls[key_count - 1] |= LV_BUTTONMATRIX_CTRL_HIDDEN;
    key_map[map_count++] = "\n";
    wide_key(ui.keyboard_upper ? "Lower" : "Shift", 40, 3, true);
    for (unsigned i = 19; i < 26; ++i) {
      letter_key(i, 2);
    }
    wide_key("Back", 43, 3, true);
  } else {
    unsigned count = numeric_editor() ? 10 : 42;
    for (unsigned i = 0; i < count; ++i) {
      if (i && i % (numeric_editor() ? 3 : 10) == 0 &&
          (numeric_editor() || i < 40)) {
        key_map[map_count++] = "\n";
      }
      letter_key(i, 1);
    }
    if (size_editor()) {
      add_key(".", 40, true);
    }
    if (ui.editor == EDIT_TIMEZONE) {
      add_key("+/-", 40, true);
    }
  }
  key_map[map_count++] = "\n";
  if (!numeric_editor()) {
    wide_key(ui.keyboard_symbols ? "ABC" : "Symbols", 41, 4, true);
    wide_key("Space", 42, 10, ui.editor != EDIT_HOSTNAME);
    wide_key(LV_SYMBOL_LEFT, 50, 3, true);
    wide_key(LV_SYMBOL_RIGHT, 51, 3, true);
    key_map[map_count++] = "\n";
  } else {
    add_key(LV_SYMBOL_LEFT, 50, true);
    add_key(LV_SYMBOL_RIGHT, 51, true);
  }
  if (numeric_editor() || ui.keyboard_symbols) {
    add_key("Back", 43, true);
  }
  add_key("Clear", 45, true);
  add_key("Cancel", 46, true);
  SettingsValues candidate;
  add_key("Done",
          44,
          ui.editor == EDIT_ZONE_SEARCH ? true
          : ui.editor >= EDIT_HOSTNAME  ? editor_values(&candidate)
                                        : ui.keyboard_text[0] != 0);
  if (size_editor()) {
    key_map[map_count++] = "\n";
    static const char *const units[] = {"Bytes", "KiB", "MiB"};
    for (unsigned i = 0; i < 3; ++i) {
      add_key(units[i], 47 + i, true);
      if (ui.size_unit == i) {
        key_controls[key_count - 1] |= LV_BUTTONMATRIX_CTRL_CHECKED;
      }
    }
  }
  key_map[map_count] = "";
  lv_keyboard_set_map(
      ui.keyboard, LV_KEYBOARD_MODE_USER_1, key_map, key_controls);
  lv_keyboard_set_mode(ui.keyboard, LV_KEYBOARD_MODE_USER_1);
  lv_buttonmatrix_set_selected_button(ui.keyboard,
                                      selected < key_count ? selected : 0);
}
static void keyboard_event(lv_event_t *event) {
  (void)event;
  unsigned selected = lv_keyboard_get_selected_button(ui.keyboard);
  if (selected < key_count &&
      !(key_controls[selected] & LV_BUTTONMATRIX_CTRL_DISABLED)) {
    ui_keyboard_input(key_actions[selected]);
  }
}
void ui_keyboard_poll(uint32_t down, uint32_t direction) {
  // Reuse the on-screen actions, including validation and secret cleanup.
  // Cancellation wins if several shortcut buttons arrive in the same sample.
  if (down & KEY_FOCUS) {
    ui_keyboard_input(46);
    return;
  }
  if (down & KEY_DONE) {
    ui_keyboard_input(44);
    return;
  }
  if (down & KEY_BACK) {
    ui_keyboard_input(43);
    return;
  }
  if (down & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
    uint32_t key = direction == KEY_UP     ? LV_KEY_UP
                   : direction == KEY_DOWN ? LV_KEY_DOWN
                   : direction == KEY_LEFT ? LV_KEY_LEFT
                                           : LV_KEY_RIGHT;
    lv_obj_send_event(ui.keyboard, LV_EVENT_KEY, &key);
  }
  if (down & KEY_CONFIRM) {
    lv_obj_send_event(ui.keyboard, LV_EVENT_VALUE_CHANGED, NULL);
  }
}
static void ui_keyboard_refresh(void) {
  size_t length = strlen(ui.keyboard_text);
  char hint[80];
  snprintf(hint,
           sizeof(hint),
           "%u/%u  START: Done / B: Backspace / SELECT: Cancel",
           (unsigned)length,
           editor_limit());
  const char *guidance = hint;
  if (ui.editor == EDIT_HOSTNAME) {
    guidance = "Name only (no .local). Blank disables discovery.";
  } else if (ui.editor == EDIT_PORT) {
    guidance = "1-65535. Port conflicts are checked when saving.";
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
    guidance = "1-65535. Edit both endpoints; Save checks the range.";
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
  }
  keyboard_layout();
}

void ui_keyboard_open(unsigned editor) {
  ui_close_dialog();
  settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
  ui.dialog = DIALOG_KEYBOARD;
  ui.editor = editor;
  ui.keyboard_password = editor == EDIT_PASSWORD;
  ui.keyboard_upper = ui.keyboard_symbols = false;
  ui.size_unit = 0;
  if (editor == EDIT_ZONE_SEARCH) {
    memcpy(ui.keyboard_text, ui.zone_query, sizeof(ui.zone_query));
  } else if (editor == EDIT_USERNAME) {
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
           editor == EDIT_ZONE_SEARCH     ? "Search timezone cities"
           : editor == EDIT_PASSWORD      ? "New FTP password"
           : editor == EDIT_USERNAME      ? "FTP username"
           : editor == EDIT_HOSTNAME      ? "Discovery name"
           : editor == EDIT_PORT          ? "FTP port"
           : editor == EDIT_LOG_SIZE      ? "Size per log file"
           : editor == EDIT_SESSIONS      ? "Maximum sessions"
           : editor == EDIT_SCROLLBACK    ? "Screen log history"
           : editor == EDIT_TIMEZONE      ? "Timezone offset"
           : editor == EDIT_PASSIVE_FIRST ? "First data port"
           : editor == EDIT_PASSIVE_LAST  ? "Last data port"
                                          : "Number of log files",
           false);
  ui.keyboard_field = lv_textarea_create(card);
  lv_obj_set_pos(ui.keyboard_field, 8, 30);
  lv_obj_set_size(ui.keyboard_field, 296, 26);
  lv_textarea_set_one_line(ui.keyboard_field, true);
  lv_textarea_set_max_length(ui.keyboard_field, editor_limit());
  lv_textarea_set_password_show_time(ui.keyboard_field, 0);
  lv_textarea_set_password_bullet(ui.keyboard_field, "*");
  lv_textarea_set_password_mode(ui.keyboard_field, ui.keyboard_password);
  lv_textarea_set_text(ui.keyboard_field, ui.keyboard_text);
  lv_obj_set_style_text_font(ui.keyboard_field, &lv_font_montserrat_14, 0);
  lv_obj_set_style_pad_all(ui.keyboard_field, 3, 0);
  lv_obj_set_style_border_width(ui.keyboard_field, 1, 0);
  lv_obj_set_style_border_color(ui.keyboard_field, lv_color_hex(0x159bd1), 0);
  lv_obj_set_style_border_width(ui.keyboard_field, 1, LV_PART_CURSOR);
  lv_obj_set_style_border_side(
      ui.keyboard_field, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
  lv_obj_set_style_border_color(
      ui.keyboard_field, lv_color_hex(0x159bd1), LV_PART_CURSOR);
  lv_textarea_set_cursor_pos(ui.keyboard_field, LV_TEXTAREA_CURSOR_LAST);
  ui.keyboard_hint =
      ui_label(card, 8, 58, 296, &lv_font_montserrat_10, "", false);
  if (size_editor()) {
    ui_label(card,
             8,
             24,
             296,
             &lv_font_montserrat_10,
             editor == EDIT_LOG_SIZE
                 ? "Per SD file; rotates when full."
                 : "In memory; works with file logging off.",
             false);
    lv_obj_set_y(ui.keyboard_field, 37);
    lv_obj_set_height(ui.keyboard_field, 21);
    lv_obj_set_y(ui.keyboard_hint, 58);
  }
  ui.keyboard = lv_keyboard_create(card);
  // Custom keys retain field validation; the textarea owns cursor/scrolling.
  lv_keyboard_set_textarea(ui.keyboard, ui.keyboard_field);
  lv_obj_remove_event_cb(ui.keyboard, lv_keyboard_def_event_cb);
  lv_obj_add_event_cb(
      ui.keyboard, keyboard_event, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_set_align(ui.keyboard, LV_ALIGN_TOP_LEFT);
  lv_obj_set_pos(ui.keyboard, 4, 76);
  lv_obj_set_size(ui.keyboard, 304, 152);
  lv_obj_set_style_bg_opa(ui.keyboard, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(ui.keyboard, 0, 0);
  lv_obj_set_style_pad_all(ui.keyboard, 0, 0);
  lv_obj_set_style_pad_row(ui.keyboard, 3, 0);
  lv_obj_set_style_pad_column(ui.keyboard, 2, 0);
  lv_obj_set_style_text_font(
      ui.keyboard, &lv_font_montserrat_12, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(ui.keyboard, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(ui.keyboard, lv_color_hex(0xf8fbfd), LV_PART_ITEMS);
  lv_obj_set_style_border_width(ui.keyboard, 1, LV_PART_ITEMS);
  lv_obj_set_style_border_color(
      ui.keyboard, lv_color_hex(0xc4d5e0), LV_PART_ITEMS);
  lv_obj_set_style_radius(ui.keyboard, 5, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(
      ui.keyboard, lv_color_hex(0xc8eafa), LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(
      ui.keyboard, lv_color_hex(0xc8eafa), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_add_state(ui.keyboard, LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
  lv_obj_set_style_border_color(
      ui.keyboard, lv_color_hex(0x159bd1), LV_PART_ITEMS | LV_STATE_FOCUS_KEY);
  lv_obj_set_style_border_width(
      ui.keyboard, 2, LV_PART_ITEMS | LV_STATE_FOCUS_KEY);
  lv_obj_set_style_text_color(
      ui.keyboard, lv_color_hex(0x8599a6), LV_PART_ITEMS | LV_STATE_DISABLED);
  settings_erase(ui.keyboard_text, sizeof(ui.keyboard_text));
  snprintf(ui.keyboard_text,
           sizeof(ui.keyboard_text),
           "%s",
           lv_textarea_get_text(ui.keyboard_field));
  ui_keyboard_refresh();
}
void ui_keyboard_input(unsigned key) {
  if (ui.dialog != DIALOG_KEYBOARD) {
    return;
  }
  if (key == 50 || key == 51) {
    if (key == 50) {
      lv_textarea_cursor_left(ui.keyboard_field);
    } else {
      lv_textarea_cursor_right(ui.keyboard_field);
    }
    return;
  }
  size_t length = strlen(ui.keyboard_text);
  if (key >= 47 && key <= 49 && size_editor()) {
    uint32_t bytes;
    if (settings_size_parse(ui.keyboard_text, ui.size_unit, &bytes)) {
      ui.size_unit = key - 47;
      settings_size_text(bytes, ui.size_unit, ui.keyboard_text);
      lv_textarea_set_text(ui.keyboard_field, ui.keyboard_text);
    }
    ui_keyboard_refresh();
    return;
  }
  if (key == 46) {
    if (ui.editor == EDIT_ZONE_SEARCH) {
      ui_zone_map_open(false);
      return;
    }
    ui_close_dialog();
    return;
  }
  if (key == 44) {
    if (ui.editor == EDIT_ZONE_SEARCH) {
      // The editor buffer is one byte larger than a query; bound the copy.
      snprintf(ui.zone_query,
               sizeof(ui.zone_query),
               "%.*s",
               (int)sizeof(ui.zone_query) - 1,
               ui.keyboard_text);
      ui_zone_map_open(true);
      return;
    }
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
      lv_textarea_add_text(ui.keyboard_field, ".");
    }
  } else if (key == 40 && ui.editor == EDIT_TIMEZONE) {
    if (ui.keyboard_text[0] == '-') {
      memmove(ui.keyboard_text, ui.keyboard_text + 1, length);
    } else if (length < editor_limit()) {
      memmove(ui.keyboard_text + 1, ui.keyboard_text, length + 1);
      ui.keyboard_text[0] = '-';
    }
    lv_textarea_set_text(ui.keyboard_field, ui.keyboard_text);
  } else if (key == 40) {
    ui.keyboard_upper = !ui.keyboard_upper;
  } else if (key == 41) {
    ui.keyboard_symbols = !ui.keyboard_symbols;
  } else if (key == 43 && length) {
    lv_textarea_delete_char(ui.keyboard_field);
  } else if (key == 45) {
    settings_erase(ui.keyboard_text, sizeof(ui.keyboard_text));
    lv_textarea_set_text(ui.keyboard_field, "");
  } else if (((key >= KEY_CHARACTER &&
               key - KEY_CHARACTER < strlen(keyboard_map())) ||
              key == 42) &&
             length < editor_limit()) {
    char character = key == 42 ? ' ' : keyboard_map()[key - KEY_CHARACTER];
    if (editor_character(character)) {
      char input[2] = {character, 0};
      lv_textarea_add_text(ui.keyboard_field, input);
    }
  }
  settings_erase(ui.keyboard_text, sizeof(ui.keyboard_text));
  snprintf(ui.keyboard_text,
           sizeof(ui.keyboard_text),
           "%s",
           lv_textarea_get_text(ui.keyboard_field));
  ui_keyboard_refresh();
}
