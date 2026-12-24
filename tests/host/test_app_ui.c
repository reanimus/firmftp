/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui.h"
#include "screenshot.h"
#include <stdlib.h>
#include "release_version.h"
#include "lvgl.h"
#include "widgets/buttonmatrix/lv_buttonmatrix_private.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../../libraries/libn3ds/include/arm11/font_6x10.h"
static void stepper_bounds(void);
static uint16_t frame[240][320];
static uint16_t top_frame[240][400];
static uint32_t clock_ms;
static uint32_t milliseconds(void) {
  return clock_ms;
}
static void flush(int x, int y, int width, int height, const uint16_t *pixels) {
  assert(x >= 0 && y >= 0 && width > 0 && height > 0 && x + width <= 320 &&
         y + height <= 240);
  for (int row = 0; row < height; row++) {
    memcpy(&frame[y + row][x], pixels + row * width, width * 2);
  }
}
// Each additional container incurs recursive ARM renderer frames. Keep the
// dashboard hierarchy shallow enough for the current native stack budget.
static unsigned widget_depth(lv_obj_t *object) {
  unsigned maximum = 0;
  for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) {
    unsigned depth = 1 + widget_depth(lv_obj_get_child(object, i));
    if (depth > maximum) {
      maximum = depth;
    }
  }
  return maximum;
}

static void tick(uint32_t keys) {
  clock_ms += 40;
  app_ui_poll(keys, keys, clock_ms);
  assert(widget_depth(lv_screen_active()) <= 7);
}
static void flush_top(
    int x, int y, int width, int height, const uint16_t *pixels) {
  assert(x >= 0 && y >= 0 && width > 0 && height > 0 && x + width <= 400 &&
         y + height <= 240);
  for (int row = 0; row < height; ++row) {
    memcpy(&top_frame[y + row][x], pixels + row * width, width * 2);
  }
}
static void tap(unsigned x, unsigned y) {
  app_ui_touch(true, x, y);
  tick(0);
  tick(0);
  app_ui_touch(false, 0, 0);
  tick(0);
  tick(0);
}
static bool has_label(lv_obj_t *object, const char *text) {
  if (lv_obj_check_type(object, &lv_label_class) &&
      !strcmp(lv_label_get_text(object), text)) {
    return true;
  }
  for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) {
    if (has_label(lv_obj_get_child(object, i), text)) {
      return true;
    }
  }
  return false;
}
static lv_obj_t *find_label(lv_obj_t *object, const char *text) {
  if (lv_obj_is_hidden(object)) {
    return NULL;
  }
  if (lv_obj_check_type(object, &lv_label_class) &&
      !strcmp(lv_label_get_text(object), text)) {
    return object;
  }
  for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) {
    lv_obj_t *found = find_label(lv_obj_get_child(object, i), text);
    if (found) {
      return found;
    }
  }
  return NULL;
}

static void tap_button(const char *caption) {
  lv_obj_t *text = find_label(lv_screen_active(), caption);
  if (!text) {
    fprintf(stderr, "Missing button: %s\n", caption);
  }
  assert(text);
  lv_obj_t *button = lv_obj_get_parent(text);
  assert(lv_obj_check_type(button, &lv_button_class));
  lv_obj_update_layout(lv_screen_active());
  lv_area_t bounds;
  lv_obj_get_coords(button, &bounds);
  tap((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2);
}

// Locate actual widgets so tests exercise their events and hit targets.
static lv_obj_t *find_widget(lv_obj_t *object, const lv_obj_class_t *type) {
  if (lv_obj_check_type(object, type)) {
    return object;
  }
  for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) {
    lv_obj_t *found = find_widget(lv_obj_get_child(object, i), type);
    if (found) {
      return found;
    }
  }
  return NULL;
}
static lv_obj_t *find_dropdown(lv_obj_t *object, const char *caption) {
  if (lv_obj_check_type(object, &lv_dropdown_class) &&
      !strcmp(lv_dropdown_get_text(object), caption)) {
    return object;
  }
  for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) {
    lv_obj_t *found = find_dropdown(lv_obj_get_child(object, i), caption);
    if (found) {
      return found;
    }
  }
  return NULL;
}
static lv_obj_t *open_level(const char *caption) {
  lv_obj_t *dropdown = find_dropdown(lv_screen_active(), caption);
  assert(dropdown);
  lv_obj_update_layout(dropdown);
  lv_area_t area;
  lv_obj_get_coords(dropdown, &area);
  tap((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
  assert(lv_dropdown_is_open(dropdown));
  return dropdown;
}

// Drive the real list with the D-pad, including entries outside its viewport.
static lv_obj_t *focus_zone(const char *caption) {
  lv_obj_t *text = find_label(lv_screen_active(), caption);
  assert(text);
  lv_obj_t *item = lv_obj_get_parent(text);
  lv_obj_t *list = lv_obj_get_parent(item);
  unsigned count = lv_obj_get_child_count(list);
  for (unsigned i = 0; i <= count; ++i) {
    tick(64);
  }
  for (unsigned i = 0; i < (unsigned)lv_obj_get_index(item); ++i) {
    tick(128);
  }
  assert(lv_obj_has_state(item, LV_STATE_FOCUSED));
  lv_area_t bounds, viewport;
  lv_obj_get_coords(item, &bounds);
  lv_obj_get_coords(list, &viewport);
  assert(bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2);
  return list;
}

// Exercise the real LVGL buttons and private edit handoff, not a parallel
// keyboard implementation. Password bytes must never appear in any label.
static bool touch_keyboard_key;
static void keyboard_key(const char *caption) {
  lv_obj_t *title = find_label(lv_screen_active(), "New FTP password");
  if (!title) {
    title = find_label(lv_screen_active(), "FTP username");
  }
  static const char *const other_titles[] = {"Search timezone cities",
                                             "Discovery name",
                                             "FTP port",
                                             "Size per log file",
                                             "Number of log files",
                                             "Maximum sessions",
                                             "Screen log history",
                                             "Timezone offset",
                                             "First data port",
                                             "Last data port"};
  for (unsigned i = 0;
       !title && i < sizeof(other_titles) / sizeof(*other_titles);
       ++i) {
    title = find_label(lv_screen_active(), other_titles[i]);
  }
  assert(title);
  lv_obj_t *card = lv_obj_get_parent(title), *keyboard = NULL;
  for (unsigned i = 0; i < lv_obj_get_child_count(card); ++i) {
    lv_obj_t *child = lv_obj_get_child(card, i);
    if (lv_obj_check_type(child, &lv_keyboard_class)) {
      keyboard = child;
    }
  }
  assert(keyboard && lv_keyboard_get_textarea(keyboard));
  lv_obj_update_layout(keyboard);
  lv_area_t keyboard_bounds;
  lv_obj_get_coords(keyboard, &keyboard_bounds);
  assert(keyboard_bounds.x1 >= 0 && keyboard_bounds.y1 >= 0 &&
         keyboard_bounds.x2 < 320 && keyboard_bounds.y2 < 240);
  lv_buttonmatrix_t *matrix = (lv_buttonmatrix_t *)keyboard;
  for (unsigned i = 0; i < matrix->btn_cnt; ++i) {
    const lv_area_t *area = &matrix->button_areas[i];
    assert(area->x1 >= 0 && area->y1 >= 0 &&
           area->x2 < lv_obj_get_width(keyboard) &&
           area->y2 < lv_obj_get_height(keyboard));
  }
  bool found = false;
  for (unsigned i = 0; i < 52; ++i) {
    const char *text = lv_buttonmatrix_get_button_text(keyboard, i);
    if (!text) {
      break;
    }
    if (!strcmp(text, caption)) {
      if (touch_keyboard_key) {
        lv_obj_update_layout(keyboard);
        lv_area_t bounds;
        lv_obj_get_coords(keyboard, &bounds);
        const lv_area_t *key =
            &((lv_buttonmatrix_t *)keyboard)->button_areas[i];
        tap(bounds.x1 + (key->x1 + key->x2) / 2,
            bounds.y1 + (key->y1 + key->y2) / 2);
      } else {
        lv_buttonmatrix_set_selected_button(keyboard, i);
        lv_obj_send_event(keyboard, LV_EVENT_VALUE_CHANGED, NULL);
      }
      found = true;
      break;
    }
  }
  assert(found);
  tick(0);
}
static void keyboard_tests(void) {
  tap_button("FTP");
  SettingsLogin edit = {0};
  tap_button("Login");
  tap_button("Password");
  assert(has_label(lv_screen_active(), "New FTP password"));
  assert(!app_ui_screenshot(true));
  assert(has_label(lv_screen_active(), "Save screenshot?"));
  tick(2);
  assert(!app_ui_screenshot(false));
  assert(has_label(lv_screen_active(), "New FTP password"));
  lv_obj_t *keyboard = find_widget(lv_screen_active(), &lv_keyboard_class);
  lv_obj_update_layout(keyboard);
  lv_buttonmatrix_t *matrix = (lv_buttonmatrix_t *)keyboard;
  // Staggered home row and wider Space; hidden half-key spacers are inert.
  assert(matrix->button_areas[11].x1 > matrix->button_areas[0].x1);
  assert(matrix->button_areas[11].x1 < matrix->button_areas[1].x1);
  assert(lv_buttonmatrix_has_button_ctrl(
      keyboard, 10, LV_BUTTONMATRIX_CTRL_HIDDEN));
  lv_buttonmatrix_set_selected_button(keyboard, 9);  // p, before home-row gap.
  tick(16);
  assert(lv_keyboard_get_selected_button(keyboard) == 11);  // a, not spacer.
  lv_buttonmatrix_set_selected_button(keyboard, 0);
  tick(8);  // START respects the same validation as Done.
  assert(app_ui_action() == APP_UI_NONE && !app_ui_take_login(&edit));
  touch_keyboard_key = true;
  keyboard_key("q");
  touch_keyboard_key = false;
  keyboard_key("Shift");
  keyboard_key("W");
  keyboard_key("Symbols");
  keyboard_key("=");
  keyboard_key("Space");
  keyboard_key("Back");
  assert(has_label(lv_screen_active(), "***"));
  assert(!has_label(lv_screen_active(), "qW="));
  keyboard_key(LV_SYMBOL_LEFT);
  keyboard_key("!");
  keyboard_key("Back");
  keyboard_key(LV_SYMBOL_RIGHT);
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && settings_login_valid(&edit));
  assert(edit.fields == SETTINGS_PASSWORD && !strcmp(edit.password, "qW="));
  assert(!app_ui_take_login(&edit));
  tap_button("Password");
  assert(!has_label(lv_screen_active(), "***"));  // Never prefill passwords.
  keyboard_key("q");
  tick(2);  // B backspaces without closing the editor.
  assert(has_label(lv_screen_active(), "New FTP password"));
  assert(!app_ui_logs_focused());
  tick(2);  // Empty backspace is harmless.
  assert(has_label(lv_screen_active(), "New FTP password"));
  keyboard_key("q");
  tick(4 | 8);  // SELECT cancels, even when START is also pressed.
  assert(!app_ui_logs_focused());
  assert(app_ui_action() == APP_UI_NONE && !app_ui_take_login(&edit));
  tap_button("Password");
  keyboard_key("q");
  keyboard_key("Clear");
  for (unsigned i = 0; i < 70; ++i) {
    keyboard_key("a");
  }
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && strlen(edit.password) == 64);
  tap_button("Username");
  keyboard_key("Clear");
  keyboard_key("Symbols");
  keyboard_key(":");  // Usernames cannot contain colon.
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);
  keyboard_key("ABC");
  for (unsigned i = 0; i < 35; ++i) {
    keyboard_key("b");
  }
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && settings_login_valid(&edit));
  assert(edit.fields == SETTINGS_USERNAME && strlen(edit.username) == 32);
  tap_button("Password");
  keyboard_key("Symbols");
  const char *symbols = "1234567890!@#$%^&*()-_=+[]{}\\|;:'\",.<>/?`~";
  touch_keyboard_key = true;
  for (const char *at = symbols; *at; ++at) {
    char legend[2] = {*at, 0};
    keyboard_key(legend);
  }
  touch_keyboard_key = false;
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && !strcmp(edit.password, symbols));
  tap_button("Password");
  tick(16);  // D-pad right then A enters the second key (w).
  tick(1);
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && !strcmp(edit.password, "w"));
  tap_button("Password");
  keyboard_key("q");
  keyboard_key("Cancel");
  assert(app_ui_action() == APP_UI_NONE && !app_ui_take_login(&edit));
  tap_button("Password");
  keyboard_key("q");
  keyboard_key("w");
  keyboard_key(LV_SYMBOL_LEFT);
  tick(2);  // Backspace uses the textarea cursor, not the end of the string.
  tick(8);  // START stages the remaining password without powering off.
  assert(!has_label(lv_screen_active(), "Power off?"));
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && !strcmp(edit.password, "w"));
  settings_erase(&edit, sizeof(edit));
}

static void enter_number(const char *text) {
  keyboard_key("Clear");
  for (const char *digit = text; *digit; ++digit) {
    char key[2] = {*digit, 0};
    keyboard_key(key);
  }
}
static lv_obj_t *find_slider(lv_obj_t *object) {
  if (lv_obj_check_type(object, &lv_slider_class)) {
    return object;
  }
  for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) {
    lv_obj_t *found = find_slider(lv_obj_get_child(object, i));
    if (found) {
      return found;
    }
  }
  return NULL;
}
static void extra_settings_tests(void) {
  SettingsValues edited;
  tap_button("FTP");
  tap_button("Name: firmftp");
  keyboard_key("Clear");
  keyboard_key("Symbols");
  keyboard_key("-");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);  // A bare hyphen is not a DNS name.
  keyboard_key("Clear");
  keyboard_key("ABC");
  keyboard_key("a");
  keyboard_key("p");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && !strcmp(edited.mdns_hostname, "ap"));
  assert(!app_ui_take_settings(&edited));
  tap_button("Name: firmftp");
  keyboard_key("Clear");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && !edited.mdns_hostname[0]);
  tap_button("Port: 2121");
  enter_number("50010");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);  // Conflicts wait for Save.
  assert(app_ui_take_settings(&edited) && edited.port == 50010);
  assert(!settings_ports_valid(&edited));
  tap_button("Port: 2121");
  enter_number("0");
  tick(8);
  assert(app_ui_action() == APP_UI_NONE);
  enter_number("65535");
  tick(8);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.port == 65535);
  tap_button("Port: 2121");
  enter_number("21");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.port == 21);
  tap_button("Port: 2121");
  enter_number("2222");
  tick(2);
  assert(has_label(lv_screen_active(), "FTP port"));
  tick(4);
  assert(!app_ui_logs_focused());
  assert(app_ui_action() == APP_UI_NONE && !app_ui_take_settings(&edited));
  tap_button("Data ports");
  assert(!has_label(lv_screen_active(), "Port: 2121"));
  assert(!has_label(lv_screen_active(), "Sessions: 4"));
  tick(2);
  assert(has_label(lv_screen_active(), "Login"));
  stepper_bounds();
  tap_button("Data ports");
  tap_button("First: 50010");
  enter_number("60000");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.passive_first == 60000);
  assert(
      !settings_ports_valid(&edited));  // Reversed draft accepted until Save.
  tap_button("Last: 50073");
  enter_number("65536");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);
  enter_number("60031");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.passive_last == 60031);
  tap_button("General");
  lv_obj_t *slider = find_slider(lv_screen_active());
  assert(slider);
  lv_obj_update_layout(lv_screen_active());
  lv_area_t bounds;
  lv_obj_get_coords(slider, &bounds);
  tap(bounds.x2 + 4, (bounds.y1 + bounds.y2) / 2);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.brightness == 1.0f);
  // Drag the thumb across the track without releasing touch.
  unsigned slider_y = (bounds.y1 + bounds.y2) / 2;
  app_ui_touch(true, bounds.x2, slider_y);
  tick(0);
  tick(0);
  app_ui_touch(true, bounds.x1, slider_y);
  tick(0);
  tick(0);
  app_ui_touch(false, bounds.x1, slider_y);
  tick(0);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.brightness == 0.0f);
  tap_button("Logs");
  stepper_bounds();
  tap_button("File size: 1.0 MiB");
  assert(has_label(lv_screen_active(), "Per SD file; rotates when full."));
  keyboard_key("Bytes");
  enter_number("4095");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);
  enter_number("16777216");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) &&
         edited.log_file_max_bytes == 16777216);
  for (unsigned i = 0; i < 10; ++i) {
    tap_button("-");
  }
  assert(lv_spinbox_get_value(
             find_widget(lv_screen_active(), &lv_spinbox_class)) == 1);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.log_keep_files == 1);
  tap_button("Appearance");
  tap_button("Screen log: 192 KiB");
  assert(
      has_label(lv_screen_active(), "In memory; works with file logging off."));
  keyboard_key("Bytes");
  enter_number("1649");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);
  enter_number("8388608");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.scrollback_bytes == 8388608);
  tap_button("FTP");
  for (unsigned i = 0; i < 40; ++i) {
    tap_button("+");
  }
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.max_sessions == 32);
  tick(32);  // Left adjusts the focused inline count.
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.max_sessions == 31);
  tap_button("General");
  tap_button("Timezone");
  assert(has_label(lv_screen_active(), "Use timezone"));
  tap(64, 78);  // Western North America proposes a city, without staging it.
  assert(has_label(lv_screen_active(), "America/Boise"));
  assert(app_ui_action() == APP_UI_NONE);
  tap_button("Search city or timezone...");
  keyboard_key("l");
  keyboard_key("o");
  keyboard_key("s");
  keyboard_key("Space");
  keyboard_key("a");
  keyboard_key("n");
  keyboard_key("g");
  keyboard_key("e");
  keyboard_key("l");
  keyboard_key("e");
  keyboard_key("s");
  tick(8);  // START submits the search, not a timezone setting.
  assert(has_label(lv_screen_active(), "America/Los_Angeles"));
  assert(!has_label(lv_screen_active(), "America/Boise"));
  assert(app_ui_action() == APP_UI_NONE);
  tick(128);  // Search -> first result, brought into view.
  tick(1);
  assert(has_label(lv_screen_active(), "Use timezone"));
  assert(has_label(lv_screen_active(), "1x"));
  tap_button("+");
  assert(has_label(lv_screen_active(), "2x"));
  lv_obj_t *map = find_widget(lv_screen_active(), &lv_image_class);
  assert(map && lv_obj_get_width(map) == 576);
  tap_button("+");
  assert(has_label(lv_screen_active(), "4x"));
  assert(
      lv_obj_has_state(lv_obj_get_parent(find_label(lv_screen_active(), "+")),
                       LV_STATE_DISABLED));
  map = find_widget(lv_screen_active(), &lv_image_class);
  assert(lv_obj_get_width(map) == 1152);
  int before_pan = lv_obj_get_x(map);
  app_ui_touch(true, 180, 110);
  tick(0);
  for (int x = 170; x >= 100; x -= 10) {
    app_ui_touch(true, x, 110);
    tick(0);
  }
  app_ui_touch(false, 100, 110);
  tick(0);
  assert(lv_obj_get_x(map) < before_pan);
  assert(has_label(lv_screen_active(), "America/Los_Angeles"));
  assert(app_ui_action() == APP_UI_NONE);  // A drag never proposes a new city.
  // Focus map from the zoom-in control, enter panning, and hit both limits.
  tick(32);
  tick(32);
  tick(32);
  tick(1);
  assert(has_label(lv_screen_active(), "D-pad: Pan / A: Choose / B: Back"));
  for (unsigned i = 0; i < 100; ++i) {
    tick(128);
    tick(16);
  }
  assert(lv_obj_get_x(map) == -864 && lv_obj_get_y(map) == -432);
  for (unsigned i = 0; i < 100; ++i) {
    tick(64);
    tick(32);
  }
  assert(lv_obj_get_x(map) == 0 && lv_obj_get_y(map) == 0);
  tick(2);  // Leaving movement preserves the proposed timezone.
  assert(has_label(lv_screen_active(), "America/Los_Angeles"));
  tap_button("-");
  tap_button("-");
  assert(has_label(lv_screen_active(), "1x"));
  assert(
      lv_obj_has_state(lv_obj_get_parent(find_label(lv_screen_active(), "-")),
                       LV_STATE_DISABLED));
  map = find_widget(lv_screen_active(), &lv_image_class);
  assert(lv_obj_get_x(map) == 0 && lv_obj_get_y(map) == 0);
  tap_button("Use timezone");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) &&
         !strcmp(edited.timezone, "America/Los_Angeles"));
  tap_button("Timezone");
  tap_button("Search city or timezone...");
  keyboard_key("z");
  keyboard_key("z");
  keyboard_key("z");
  tick(8);
  assert(
      has_label(lv_screen_active(),
                "No matching timezone cities.\nTry a region or another name."));
  tick(2);  // Return to the map with no staged setting.
  assert(has_label(lv_screen_active(), "Use timezone"));
  tap_button("zzz");
  tick(4);  // Cancel search returns to map without switching log focus.
  assert(has_label(lv_screen_active(), "Use timezone"));
  assert(!app_ui_logs_focused() && app_ui_action() == APP_UI_NONE);
  tap_button("Cancel");
  tap_button("Timezone");
  // Controller map movement remains bounded; A proposes, B leaves movement.
  tick(16);
  tick(16);
  tick(1);
  for (unsigned i = 0; i < 80; ++i) {
    tick(64);
  }
  tick(1);
  assert(app_ui_action() == APP_UI_NONE);
  tap_button("All zones");
  tap_button("America/");
  focus_zone("Argentina/");
  tap_button("Argentina/");
  assert(has_label(lv_screen_active(), "America/Argentina/"));
  tick(2);
  assert(has_label(lv_screen_active(), "America/"));
  tick(2);
  assert(has_label(lv_screen_active(), "Choose timezone"));
  assert(!has_label(lv_screen_active(), "Next"));
  assert(!has_label(lv_screen_active(), "Previous"));
  lv_obj_t *list = focus_zone("Etc/");
  assert(lv_obj_get_scroll_y(list) > 0);
  tick(1);
  list = focus_zone("UTC");
  assert(lv_obj_get_scroll_y(list) > 0);
  // Every row remains reachable. At the end, Down reaches fixed Back and
  // clamps there; Up returns to the last row without overscrolling.
  unsigned count = lv_obj_get_child_count(list);
  for (unsigned i = 0; i <= count; ++i) {
    tick(128);
  }
  lv_obj_t *back = lv_obj_get_parent(find_label(lv_screen_active(), "Back"));
  assert(lv_obj_has_state(back, LV_STATE_FOCUSED));
  assert(lv_obj_get_scroll_bottom(list) >= 0);
  tick(64);
  assert(lv_obj_has_state(lv_obj_get_child(list, count - 1), LV_STATE_FOCUSED));
  focus_zone("UTC");
  tick(2);
  lv_obj_t *etc = lv_obj_get_parent(find_label(lv_screen_active(), "Etc/"));
  assert(lv_obj_has_state(etc, LV_STATE_FOCUSED));
  assert(lv_obj_get_scroll_y(lv_obj_get_parent(etc)) > 0);
  tick(1);
  // Dragging scrolls without selecting a row or snapping to keyboard focus.
  list = focus_zone("GMT");
  int32_t before_drag = lv_obj_get_scroll_y(list);
  app_ui_touch(true, 140, 178);
  tick(0);
  for (unsigned y = 170; y >= 80; y -= 10) {
    app_ui_touch(true, 140, y);
    tick(0);
  }
  app_ui_touch(false, 140, 80);
  for (unsigned i = 0; i < 25; ++i) {
    tick(0);
  }
  assert(lv_obj_get_scroll_y(list) > before_drag);
  assert(app_ui_action() == APP_UI_NONE);
  focus_zone("UTC");
  tap_button("UTC");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && !strcmp(edited.timezone, "Etc/UTC"));
  tap_button("Files");
  tap_button("Protection: On");
  assert(app_ui_action() == APP_UI_WRITE_PROTECT);
  tap_button("Upload: Staged");
  assert(app_ui_action() == APP_UI_UPLOAD_MODE);
  // Each battery option stages its own boolean and leaves the other alone.
  // The presented settings have both enabled.
  tap_button("Lock at 5%");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && !edited.low_battery_lock &&
         edited.critical_battery_drain == 1);
  tap_button("Power off at 0%");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && !edited.critical_battery_drain &&
         edited.low_battery_lock == 1);
}

static void stepper_bounds(void) {
  lv_obj_t *value = find_widget(lv_screen_active(), &lv_spinbox_class);
  assert(value);
  lv_obj_t *row = lv_obj_get_parent(value);
  bool focused = lv_obj_has_state(row, LV_STATE_FOCUSED);
  lv_area_t original = {0};
  for (unsigned selected = 0; selected < 2; ++selected) {
    if (selected) {
      lv_obj_add_state(row, LV_STATE_FOCUSED);
    } else {
      lv_obj_remove_state(row, LV_STATE_FOCUSED);
    }
    lv_obj_update_layout(row);
    lv_area_t outside;
    lv_obj_get_coords(row, &outside);
    int border = lv_obj_get_style_border_width(row, 0);
    assert(border == 2 && lv_obj_get_style_border_post(row, 0));
    for (unsigned index = 0; index < lv_obj_get_child_count(row); ++index) {
      lv_area_t child;
      lv_obj_get_coords(lv_obj_get_child(row, index), &child);
      assert(child.x1 >= outside.x1 + border &&
             child.x2 <= outside.x2 - border);
      assert(child.y1 >= outside.y1 + border &&
             child.y2 <= outside.y2 - border);
    }
    lv_area_t current;
    lv_obj_get_coords(value, &current);
    if (!selected) {
      original = current;
    } else {
      assert(!memcmp(&original, &current, sizeof(current)));
    }
  }
  if (!focused) {
    lv_obj_remove_state(row, LV_STATE_FOCUSED);
  }
}

static void offline_guidance_fits(const AppUiSnapshot *snapshot) {
  lv_obj_t *screen = lv_screen_active();
  lv_obj_t *heading = find_label(screen, snapshot->status);
  lv_obj_t *guidance = find_label(screen, snapshot->guidance);
  assert(heading && guidance);
  lv_point_t size;
  lv_text_get_size(&size,
                   snapshot->status,
                   lv_obj_get_style_text_font(heading, 0),
                   0,
                   0,
                   LV_COORD_MAX,
                   LV_TEXT_FLAG_NONE);
  assert(size.x <= lv_obj_get_width(heading));
  lv_text_get_size(&size,
                   snapshot->guidance,
                   lv_obj_get_style_text_font(guidance, 0),
                   0,
                   0,
                   lv_obj_get_width(guidance),
                   LV_TEXT_FLAG_NONE);
  assert(size.y <= lv_obj_get_height(guidance));
  lv_obj_t *network_label = find_label(screen, "Wi-Fi  Not selected");
  assert(network_label &&
         lv_obj_get_y(guidance) + size.y <= lv_obj_get_y(network_label));
  assert(has_label(screen, "Port 0"));
  assert(!find_label(screen, "Port 0"));
}

static lv_obj_t *wifi_marker(lv_obj_t *screen) {
  for (unsigned i = 0; i < lv_obj_get_child_count(screen); ++i) {
    lv_obj_t *child = lv_obj_get_child(screen, i);
    if (lv_obj_check_type(child, &lv_label_class) &&
        !strcmp(lv_label_get_text(child), LV_SYMBOL_CLOSE)) {
      return child;
    }
  }
  assert(false);
  return NULL;
}
static bool wifi_cross_visible(lv_obj_t *screen) {
  return !lv_obj_is_hidden(wifi_marker(screen));
}
static void labels_fit(lv_obj_t *object) {
  if (lv_obj_check_type(object, &lv_label_class)) {
    lv_point_t size;
    lv_text_get_size(&size,
                     lv_label_get_text(object),
                     lv_obj_get_style_text_font(object, 0),
                     0,
                     0,
                     LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    if (size.x > lv_obj_get_width(object)) {
      fprintf(stderr,
              "Label overflow: %s (%d > %d)\n",
              lv_label_get_text(object),
              (int)size.x,
              (int)lv_obj_get_width(object));
    }
    assert(size.x <= lv_obj_get_width(object));
    assert(size.y <= lv_obj_get_height(object));
  }
  for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) {
    labels_fit(lv_obj_get_child(object, i));
  }
}
static void header_labels_do_not_overlap(lv_obj_t *screen) {
  int title_right = 0, storage_left = 0, storage_right = 0;
  int battery_left = 0, battery_right = 0, clock_left = 0;
  int wifi_left = lv_obj_get_x(wifi_marker(screen));
  for (unsigned i = 0; i < lv_obj_get_child_count(screen); ++i) {
    lv_obj_t *child = lv_obj_get_child(screen, i);
    if (!lv_obj_check_type(child, &lv_label_class)) {
      if (lv_obj_get_child_count(child) == 2) {
        battery_left = lv_obj_get_x(child);
        battery_right = battery_left + lv_obj_get_width(child);
        assert(battery_left == 314 && lv_obj_get_width(child) == 42);
        lv_obj_t *icon = lv_obj_get_child(child, 0);
        lv_obj_t *percent = lv_obj_get_child(child, 1);
        int left_margin = lv_obj_get_x(icon);
        int right_margin =
            42 - lv_obj_get_x(percent) - lv_obj_get_width(percent);
        assert(left_margin >= 0 && right_margin >= 0);
        assert(left_margin - right_margin >= -1 &&
               left_margin - right_margin <= 1);
      }
      continue;
    }
    const char *text = lv_label_get_text(child);
    lv_point_t size;
    lv_text_get_size(&size,
                     text,
                     lv_obj_get_style_text_font(child, 0),
                     0,
                     0,
                     LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    if (!strncmp(text, "Activity Log", 12)) {
      assert(lv_obj_get_x(child) == 8 && lv_obj_get_y(child) == 3);
      title_right = lv_obj_get_x(child) + size.x;
    } else if (!strncmp(text, "SD ", 3)) {
      assert(lv_obj_get_y(child) == 6);
      storage_left = lv_obj_get_x(child);
      storage_right = storage_left + size.x;
    } else if (strchr(text, ':') && strlen(text) == 5) {
      clock_left = lv_obj_get_x(child);
      assert(size.x <= lv_obj_get_width(child));
      assert(clock_left == 362 && lv_obj_get_width(child) == 30);
      assert(lv_obj_get_style_text_align(child, 0) == LV_TEXT_ALIGN_CENTER);
    } else if (!strncmp(text, "Log File", 8)) {
      assert(lv_obj_get_x(child) == 8 && lv_obj_get_y(child) == 22);
    }
  }
  assert(title_right && storage_left >= title_right + 4);
  assert(wifi_left == 293 && storage_right == 287);
  assert(wifi_left - storage_right == 6);
  assert(battery_left - (wifi_left + 15) == 6);
  assert(clock_left - battery_right == 6);
}
static lv_obj_t *find_scroll_viewport(lv_obj_t *object) {
  if (lv_obj_is_scrollable(object) &&
      lv_obj_get_scroll_dir(object) == LV_DIR_VER) {
    return object;
  }
  for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) {
    lv_obj_t *found = find_scroll_viewport(lv_obj_get_child(object, i));
    if (found) {
      return found;
    }
  }
  return NULL;
}

static void check_scroll_ends(bool scrollable_content) {
  lv_obj_t *viewport = find_scroll_viewport(lv_screen_active());
  assert(viewport);
  lv_obj_update_layout(viewport);
  int maximum =
      lv_obj_get_scroll_top(viewport) + lv_obj_get_scroll_bottom(viewport);
  if (maximum < 0) {
    maximum = 0;
  }
  assert((maximum > 0) == scrollable_content);
  tick(0);
  // Exercise real held-key repeat, including repeated steps at each boundary.
  for (unsigned direction = 0; direction < 2; ++direction) {
    uint32_t key = direction ? 64 : 128;
    for (unsigned repeat = 0; repeat < 100; ++repeat) {
      clock_ms += 100;
      app_ui_poll(key, repeat ? 0 : key, clock_ms);
      int position = lv_obj_get_scroll_y(viewport);
      assert(position >= 0 && position <= maximum);
    }
    assert(lv_obj_get_scroll_y(viewport) == (direction ? 0 : maximum));
    tick(0);
  }
}

// Detail dialogs never scroll, so every visible label must lie inside the
// tile or card that holds it.
static void labels_inside(lv_obj_t *object) {
  if (lv_obj_is_hidden(object)) {
    return;
  }
  // Leaf widgets keep LVGL's default flag; only a container could scroll.
  assert(!lv_obj_get_child_count(object) || !lv_obj_is_scrollable(object));
  lv_area_t bounds;
  lv_obj_get_coords(object, &bounds);
  for (unsigned i = 0; i < lv_obj_get_child_count(object); ++i) {
    lv_obj_t *child = lv_obj_get_child(object, i);
    if (lv_obj_check_type(child, &lv_label_class) && !lv_obj_is_hidden(child)) {
      lv_area_t area;
      lv_obj_get_coords(child, &area);
      if (area.x1 < bounds.x1 || area.x2 > bounds.x2 || area.y1 < bounds.y1 ||
          area.y2 > bounds.y2) {
        fprintf(
            stderr, "Label outside its tile: %s\n", lv_label_get_text(child));
      }
      assert(area.x1 >= bounds.x1 && area.x2 <= bounds.x2 &&
             area.y1 >= bounds.y1 && area.y2 <= bounds.y2);
    }
    labels_inside(child);
  }
}

// The open dialog is the newest child of the screen; its card comes first.
static lv_obj_t *dialog_card(void) {
  lv_obj_t *overlay = lv_obj_get_child(lv_screen_active(), -1);
  assert(overlay && lv_obj_get_width(overlay) == 320);
  lv_obj_t *card = lv_obj_get_child(overlay, 0);
  lv_obj_update_layout(card);
  assert(lv_obj_get_width(card) == 304 && lv_obj_get_height(card) == 224);
  return card;
}

static void dialog_fits(void) {
  labels_inside(dialog_card());
}

// A value shown whole. An ellipsis would have replaced the label's text, so
// finding the exact text proves it; a single line must also fit its width.
static void shown_whole(const char *text) {
  lv_obj_t *label = find_label(lv_screen_active(), text);
  if (!label) {
    fprintf(stderr, "Not shown whole: %s\n", text);
  }
  assert(label);
  if (lv_label_get_long_mode(label) == LV_LABEL_LONG_MODE_WRAP) {
    return;
  }
  lv_obj_update_layout(label);
  lv_point_t extent;
  lv_text_get_size(&extent,
                   text,
                   lv_obj_get_style_text_font(label, LV_PART_MAIN),
                   0,
                   0,
                   LV_COORD_MAX,
                   LV_TEXT_FLAG_NONE);
  assert(extent.x <= lv_obj_get_width(label));
}

static void scroll_boundaries(AppUiSnapshot *snapshot) {
  tap(50, 218);  // Connect.
  tap(80, 181);
  assert(has_label(lv_screen_active(), "Username"));
  dialog_fits();
  tap(48, 207);
  app_ui_password("short-test-value");
  tick(0);
  dialog_fits();
  // A short password is shown large.
  assert(lv_obj_get_style_text_font(
             find_label(lv_screen_active(), "short-test-value"),
             LV_PART_MAIN) == &lv_font_montserrat_20);
  tap(48, 207);
  // Maximum configured credentials remain complete without scrolling, even in
  // the widest glyphs. The password label borrows the private static buffer,
  // which must be erased when closed.
  char saved_username[sizeof(snapshot->username)];
  memcpy(saved_username, snapshot->username, sizeof(saved_username));
  for (unsigned widest = 0; widest < 2; ++widest) {
    memset(
        snapshot->username, widest ? 'W' : 'u', sizeof(snapshot->username) - 1);
    snapshot->username[sizeof(snapshot->username) - 1] = 0;
    char password[65];
    memset(password, widest ? 'W' : 'p', sizeof(password) - 1);
    password[sizeof(password) - 1] = 0;
    app_ui_present(snapshot);
    app_ui_password(password);
    tick(0);
    lv_obj_t *credentials = find_label(lv_screen_active(), password);
    assert(credentials);
    const char *private_text = lv_label_get_text(credentials);
    dialog_fits();
    shown_whole(snapshot->username);
    assert(has_label(lv_screen_active(), "Hidden in 30 seconds"));
    tap(48, 207);
    for (size_t index = 0; index < sizeof(password); ++index) {
      assert(private_text[index] == 0);
    }
  }
  memcpy(snapshot->username, saved_username, sizeof(saved_username));
  app_ui_present(snapshot);
  tap(120, 218);  // Empty transfer list fits its viewport.
  check_scroll_ends(false);
  snapshot->client_count = APP_UI_MAX_CLIENTS;
  for (unsigned index = 0; index < APP_UI_MAX_CLIENTS; ++index) {
    AppUiTransfer *transfer = &snapshot->clients[index];
    *transfer = (AppUiTransfer){.session_id = index + 1,
                                .authenticated = true,
                                .transferring = true,
                                .uploading = index % 2,
                                .slot = index,
                                .bytes = 24u * 1024u * 1024u};
    strcpy(transfer->peer, "192.0.2.20");
    snprintf(
        transfer->filename, sizeof(transfer->filename), "backup-%u.zip", index);
  }
  app_ui_present(snapshot);
  tick(0);
  check_scroll_ends(true);
  assert(find_label(lv_screen_active(), "32 active / 32 connections"));
  assert(find_label(lv_screen_active(), "24.0 MiB"));
  lv_obj_t *list = find_scroll_viewport(lv_screen_active());
  lv_obj_t *first =
      lv_obj_get_parent(find_label(lv_screen_active(), "backup-0.zip"));
  snapshot->clients[0].download_total = 48u * 1024u * 1024u;
  snapshot->clients[0].rate_valid = true;
  snapshot->clients[0].bytes_per_second = 512u * 1024u;
  app_ui_present(snapshot);
  assert(has_label(lv_screen_active(), "50%  0:48 left"));
  assert(has_label(lv_screen_active(), "24.0 MiB  512.0 KiB/s"));
  snapshot->clients[0].bytes_per_second = 0;
  app_ui_present(snapshot);
  assert(has_label(lv_screen_active(), "50%") &&
         !has_label(lv_screen_active(), "50%  0:48 left"));
  assert(lv_obj_get_parent(find_label(lv_screen_active(), "backup-0.zip")) ==
         first);
  assert(lv_obj_get_scroll_y(list) == 0);
  app_ui_touch(true, 140, 178);
  tick(0);
  for (unsigned y = 170; y >= 80; y -= 10) {
    app_ui_touch(true, 140, y);
    tick(0);
  }
  app_ui_touch(false, 0, 0);
  for (unsigned frame = 0; frame < 25; ++frame) {
    tick(0);
  }
  int position = lv_obj_get_scroll_y(list);
  assert(position > 0);
  snapshot->clients[0].bytes++;
  app_ui_present(snapshot);
  assert(lv_obj_get_scroll_y(list) == position);
  snapshot->clients[0].transferring = false;
  app_ui_present(snapshot);
  assert(find_label(lv_screen_active(), "31 active / 32 connections"));
  lv_obj_t *active_card =
      lv_obj_get_parent(find_label(lv_screen_active(), "backup-1.zip"));
  lv_obj_t *idle_card =
      lv_obj_get_parent(find_label(lv_screen_active(), "Ready"));
  assert(lv_obj_get_y(active_card) < lv_obj_get_y(idle_card));
  // A new, shorter snapshot must use its new bounds on the next key press.
  tick(128);
  snapshot->client_count = 0;
  app_ui_present(snapshot);
  tick(128);
  check_scroll_ends(false);
  snapshot->recent_count = 2;
  snapshot->recent[0] =
      (AppUiFileResult){.filename = "notes.txt",
                        .failed = true,
                        .reason = "File busy. Try again later"};
  snapshot->recent[1] = (AppUiFileResult){
      .filename = "holiday.jpg", .uploading = true, .bytes = 2048};
  app_ui_present(snapshot);
  assert(has_label(lv_screen_active(), "Failed: File busy. Try again later"));
  assert(has_label(lv_screen_active(), "Received  2.0 KiB"));
  snapshot->recent_count = 0;
  app_ui_present(snapshot);
  tap(50, 218);
}

static void ftp_restart_confirmation(AppUiSettings *settings) {
  settings->confirm_ftp_restart = true;
  settings->restart_clients = 3;
  app_ui_settings_present(settings);
  assert(find_label(lv_screen_active(), "Restart FTP?"));
  tick(2);
  assert(app_ui_action() == APP_UI_CANCEL_FTP_SAVE);
  app_ui_settings_present(settings);
  tap_button("Save & restart");
  assert(app_ui_action() == APP_UI_CONFIRM_FTP_SAVE);
  settings->confirm_ftp_restart = false;
  app_ui_settings_present(settings);
}

static void shutdown_confirmation(AppUiSettings *settings) {
  settings->dirty = true;
  settings->saving = false;
  app_ui_settings_present(settings);
  tap(195, 218);
  tap_button("Power off");
  assert(has_label(lv_screen_active(), "Power off?"));
  assert(app_ui_action() == APP_UI_NONE);
  tick(1);  // Cancel is the default selection.
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);
  assert(!has_label(lv_screen_active(), "Power off?"));

  tap_button("Power off");
  assert(has_label(lv_screen_active(), "Power off?"));
  app_ui_poll(8, 0, clock_ms += 1000);
  assert(app_ui_action() == APP_UI_NONE);
  tick(2);
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);
  tap_button("Power off");
  tap_button("Save and power off");
  assert(app_ui_action() == APP_UI_SAVE_AND_SHUTDOWN);
  settings->saving = true;
  strcpy(settings->status, "Saving to SD card...");
  app_ui_settings_present(settings);
  assert(has_label(lv_screen_active(), "Wait and power off"));
  tap_button("Discard and power off");
  assert(app_ui_action() == APP_UI_NONE);
  tap_button("Cancel");
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);

  settings->saving = false;
  app_ui_settings_present(settings);
  tap_button("Power off");
  tap_button("Save and power off");
  assert(app_ui_action() == APP_UI_SAVE_AND_SHUTDOWN);
  strcpy(settings->status, "Save failed (1).\nChanges not saved.");
  app_ui_settings_present(settings);
  assert(has_label(lv_screen_active(), settings->status));
  assert(app_ui_action() == APP_UI_NONE);
  tap_button("Discard and power off");
  assert(app_ui_action() == APP_UI_SHUTDOWN);

  // An ordinary Save may finish while the prompt is waiting for a choice.
  settings->saving = true;
  app_ui_settings_present(settings);
  tap_button("Power off");
  settings->saving = false;
  settings->dirty = false;
  strcpy(settings->status, "Saved. Settings active.");
  app_ui_settings_present(settings);
  assert(has_label(lv_screen_active(), settings->status));
  assert(!has_label(lv_screen_active(), "Save and power off"));
  tap_button("Discard and power off");
  assert(app_ui_action() == APP_UI_NONE);
  tick(64);  // Cancel -> Power off (skip the disabled Discard button).
  tick(1);
  assert(app_ui_action() == APP_UI_SAVE_AND_SHUTDOWN);
  tap_button("Cancel");
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);
  tick(8);
  assert(app_ui_action() == APP_UI_NONE);
  tap_button("Power off");
  assert(app_ui_action() == APP_UI_SHUTDOWN);
  app_ui_confirm_interruption();
  assert(has_label(lv_screen_active(), "Stop transfers?"));
  tick(1);
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);
  app_ui_confirm_interruption();
  tick(2);
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);
  app_ui_confirm_interruption();
  tap_button("Stop transfers and power off");
  assert(app_ui_action() == APP_UI_CONFIRM_INTERRUPTION);

  // The physical button is available away from Server, even when idle.
  tap(50, 218);
  app_ui_power_pressed(false);
  app_ui_power_pressed(false);
  tick(0);
  assert(has_label(lv_screen_active(), "Release POWER"));
  assert(has_label(lv_screen_active(), "Power off?"));
  assert(app_ui_action() == APP_UI_NONE);
  tick(1);
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);
  app_ui_power_pressed(false);
  tick(0);
  tick(64);
  tick(1);
  assert(app_ui_action() == APP_UI_SHUTDOWN);  // Recheck live transfers.
  app_ui_power_pressed(true);
  tick(0);
  assert(has_label(lv_screen_active(), "Release POWER"));
  assert(has_label(lv_screen_active(), "Stop transfers?"));
  tick(2);
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);
  app_ui_power_pressed(true);
  tap_button("Stop transfers and power off");
  assert(app_ui_action() == APP_UI_CONFIRM_INTERRUPTION);
  settings->dirty = true;
  strcpy(settings->status, "Unsaved changes.\nActive now; save to keep.");
  app_ui_settings_present(settings);
  app_ui_power_pressed(true);
  assert(has_label(lv_screen_active(), "Active transfers will be cancelled."));
  assert(has_label(lv_screen_active(), "Save and power off"));
  tick(1);
  assert(app_ui_action() == APP_UI_CANCEL_SHUTDOWN);
  tap(195, 218);
}

// WCAG relative luminance and contrast of two RGB565 pixels.
static double pixel_luminance(uint16_t pixel) {
  const double parts[3] = {((pixel >> 11) & 31) / 31.0,
                           ((pixel >> 5) & 63) / 63.0,
                           (pixel & 31) / 31.0};
  const double weights[3] = {0.2126, 0.7152, 0.0722};
  double sum = 0;
  for (unsigned i = 0; i < 3; ++i) {
    double linear = parts[i] <= 0.03928 ? parts[i] / 12.92
                                        : pow((parts[i] + 0.055) / 1.055, 2.4);
    sum += weights[i] * linear;
  }
  return sum;
}

static double pixel_contrast(uint16_t first, uint16_t second) {
  double a = pixel_luminance(first), b = pixel_luminance(second);
  return ((a > b ? a : b) + 0.05) / ((a > b ? b : a) + 0.05);
}

// Every log theme colors each row by its entry's level: four colors that
// differ from one another and stay readable on the theme's own background.
// The viewer is given rows of 'M', whose ink and gaps come from the font.
static void log_themes(lv_obj_t *top_screen,
                       const LogDisplayStatus *status,
                       const char rows[][LOG_COLUMNS + 1]) {
  unsigned ink_x = 0, ink_y = 0, gap_x = 0, gap_y = 0;
  for (unsigned y = 0; y < 10; ++y) {
    for (unsigned x = 0; x < 6; ++x) {
      if (default_font['M' * 10 + y] & (0x80u >> x)) {
        ink_x = x;
        ink_y = y;
      } else {
        gap_x = x;
        gap_y = y;
      }
    }
  }
  LogLevel levels[APP_UI_LOG_ROWS];
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    levels[row] = (LogLevel)(row % 4);
  }
  static uint16_t frames[SETTINGS_LOG_THEMES][240][400];
  for (unsigned theme = 0; theme < SETTINGS_LOG_THEMES; ++theme) {
    app_ui_log_theme(theme);
    app_ui_log_present(status, rows, levels, APP_UI_LOG_ROWS, false);
    tick(0);
    memcpy(frames[theme], top_frame, sizeof(top_frame));
    // Sample the middle of each row, clear of the card's rounded corners.
    const unsigned column = 2 + 30 * 6;
    uint16_t card = top_frame[35 + 4 * 10 + gap_y][column + gap_x];
    uint16_t ink[4];
    for (unsigned level = 0; level < 4; ++level) {
      ink[level] = top_frame[35 + (4 + level) * 10 + ink_y][column + ink_x];
      double contrast = pixel_contrast(ink[level], card);
      if (contrast < 3.0) {
        fprintf(stderr,
                "Theme %u level %u contrast %.2f\n",
                theme,
                level,
                contrast);
      }
      assert(contrast >= 3.0);
      // The same level has the same color on every row that carries it.
      assert(top_frame[35 + (8 + level) * 10 + ink_y][column + ink_x] ==
             ink[level]);
      assert(top_frame[35 + (4 + level) * 10 + gap_y][column + gap_x] == card);
    }
    for (unsigned first = 0; first < 4; ++first) {
      for (unsigned second = first + 1; second < 4; ++second) {
        assert(ink[first] != ink[second]);
      }
    }
    // Header text stays readable on the page color behind it.
    lv_obj_t *title = find_label(top_screen, "Activity Log (Info)");
    assert(title);
    uint16_t page = top_frame[1][200];
    assert(pixel_contrast(
               lv_color_to_u16(lv_obj_get_style_text_color(title, 0)), page) >=
           2.9);
    assert(pixel_contrast(
               lv_color_to_u16(lv_obj_get_style_text_color(top_screen, 0)),
               page) >= 4.0);
    if (theme == 0) {
      // System is the look before themes: white card, the same ink for INFO.
      assert(card == 0xffff && page == lv_color_to_u16(lv_color_hex(0xeef3f6)));
      assert(ink[LOG_INFO] == lv_color_to_u16(lv_color_hex(0x263e50)));
      // Error rows are a brighter red than the bottom screen uses.
      assert(ink[LOG_ERROR] == lv_color_to_u16(lv_color_hex(0xe00000)));
      assert(ink[LOG_WARN] == lv_color_to_u16(lv_color_hex(0x9a6200)));
      // Debug lines are magenta so that they stand out from ordinary ones.
      assert(ink[LOG_DEBUG] == lv_color_to_u16(lv_color_hex(0xc000c0)));
    }
    // A failed log file is flagged in the theme's own alert color.
    LogDisplayStatus failed = *status;
    failed.file_state = LOG_DISPLAY_FILE_ERROR;
    app_ui_log_present(&failed, rows, levels, APP_UI_LOG_ROWS, false);
    lv_obj_t *alert = find_label(top_screen, "Log File Error");
    assert(alert && lv_color_to_u16(lv_obj_get_style_text_color(alert, 0)) ==
                        ink[LOG_ERROR]);
    for (unsigned earlier = 0; earlier < theme; ++earlier) {
      assert(memcmp(frames[earlier], frames[theme], sizeof(top_frame)));
    }
  }
  // Choosing a theme recolors rows already on screen, without a new snapshot.
  app_ui_log_theme(2);
  tick(0);
  assert(!memcmp(frames[2] + 35, top_frame + 35, 190 * sizeof(top_frame[0])));
  // Without levels every row is an INFO row, and an index out of range is the
  // default theme.
  app_ui_log_theme(SETTINGS_LOG_THEMES);
  app_ui_log_present(status, rows, NULL, APP_UI_LOG_ROWS, false);
  tick(0);
  uint16_t info =
      frames[0][35 + (4 + LOG_INFO) * 10 + ink_y][2 + 30 * 6 + ink_x];
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    assert(top_frame[35 + row * 10 + ink_y][2 + 30 * 6 + ink_x] == info);
  }
  assert(top_frame[1][200] == frames[0][1][200]);
}

// Settings > Logs > Appearance holds the theme and the screen log size. Each
// press of Theme stages the next one, B returns, and the labels fit.
static void log_appearance(AppUiSettings *settings) {
  tap_button("Appearance");
  assert(has_label(lv_screen_active(), "On screen"));
  assert(!has_label(lv_screen_active(), "On SD card"));
  assert(find_label(lv_screen_active(), "Theme: System"));
  assert(find_label(lv_screen_active(), "Screen log: 192 KiB"));
  static const char *const names[SETTINGS_LOG_THEMES] = {
      "Theme: System",
      "Theme: Solarized Light",
      "Theme: Solarized Dark",
      "Theme: Gruvbox Dark",
      "Theme: Dracula",
      "Theme: Nord",
      "Theme: Catppuccin Mocha",
      "Theme: Tokyo Night",
      "Theme: Atom One Dark",
      "Theme: Rose Pine"};
  for (unsigned step = 1; step <= SETTINGS_LOG_THEMES; ++step) {
    tap_button(names[step - 1]);
    assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
    SettingsValues edited;
    assert(app_ui_take_settings(&edited) &&
           edited.log_theme == step % SETTINGS_LOG_THEMES);
    assert(settings_values_valid(&edited));
    settings->values = edited;
    app_ui_settings_present(settings);
    lv_obj_t *label =
        find_label(lv_screen_active(), names[step % SETTINGS_LOG_THEMES]);
    assert(label);
    lv_obj_update_layout(lv_screen_active());
    lv_obj_t *button = lv_obj_get_parent(label);
    assert(lv_obj_get_width(label) <= lv_obj_get_width(button) - 8);
    assert(lv_obj_get_height(label) <= lv_obj_get_height(button) - 4);
    shown_whole(names[step % SETTINGS_LOG_THEMES]);
    // The interface fonts hold ASCII and symbols only, and a missing glyph is
    // skipped without a placeholder: a name with an accented letter would
    // silently lose it.
    const lv_font_t *font = lv_obj_get_style_text_font(label, 0);
    for (const char *text = lv_label_get_text(label); *text; ++text) {
      lv_font_glyph_dsc_t glyph;
      assert((unsigned char)*text < 0x80);
      assert(lv_font_get_glyph_dsc(font, &glyph, (unsigned char)*text, 0));
    }
  }
  // The controller reaches Theme first; A cycles it like a tap.
  tick(1);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  SettingsValues pressed;
  assert(app_ui_take_settings(&pressed) && pressed.log_theme == 1);
  // The largest screen log size still fits its button here.
  settings->values.scrollback_bytes = LOG_SCROLLBACK_MAX;
  app_ui_settings_present(settings);
  shown_whole("Screen log: 8192 KiB");
  settings->values.scrollback_bytes = 196608;
  app_ui_settings_present(settings);
  // B returns to the Logs page; so does choosing the section again.
  tick(2);
  assert(has_label(lv_screen_active(), "On SD card"));
  assert(!find_label(lv_screen_active(), "Theme: System"));
  tap_button("Appearance");
  assert(find_label(lv_screen_active(), "Theme: System"));
  tap_button("Logs");
  assert(has_label(lv_screen_active(), "On SD card"));
}

// The highlighted row of an open level list stays inside the list's rounded
// border. It used to be painted as a full-width square band over the side
// borders and, for the first or last option, over the rounded corners.
static void dropdown_selection_clipped(AppUiSettings *settings) {
  const uint16_t highlight = lv_color_to_u16(lv_color_hex(0xc8eafa));
  const uint16_t border = lv_color_to_u16(lv_color_hex(0x159bd1));
  uint32_t saved_level = settings->values.file_level;
  for (unsigned last = 0; last < 2; ++last) {
    settings->values.file_level = last ? 3 : 0;
    app_ui_settings_present(settings);
    lv_obj_t *dropdown = open_level(last ? "File: Debug" : "File: Error");
    tick(0);
    lv_obj_t *list = lv_dropdown_get_list(dropdown);
    lv_obj_update_layout(list);
    lv_area_t area;
    lv_obj_get_coords(list, &area);
    assert(area.x1 >= 0 && area.x2 < 320 && area.y1 >= 0 && area.y2 < 240);
    // The selected option is the one against the top or the bottom edge.
    int edge = last ? area.y2 : area.y1;
    int row = last ? area.y2 - 8 : area.y1 + 8;
    int middle = (area.x1 + area.x2) / 2;
    assert(frame[row][area.x1 + 4] == highlight &&
           frame[row][middle] == highlight);
    // The side borders run through the highlighted row, and the edge border
    // runs across it.
    assert(frame[row][area.x1] == border && frame[row][area.x2] == border);
    assert(frame[edge][middle] == border);
    // Nothing of the highlight shows outside the rounded corners.
    for (int inset = 0; inset < 2; ++inset) {
      int y = last ? area.y2 - inset : area.y1 + inset;
      assert(frame[y][area.x1] != highlight && frame[y][area.x2] != highlight);
      assert(frame[y][area.x1] != border && frame[y][area.x2] != border);
    }
    tick(2);
    assert(!lv_dropdown_is_open(dropdown));
  }
  settings->values.file_level = saved_level;
  app_ui_settings_present(settings);
}

// Sync time opens a chooser. Each service is its own button, an unavailable
// one is disabled, and the choice travels with the action.
static void time_dialog(AppUiSnapshot *status) {
  status->time_sources[0].available = status->time_sources[1].available = true;
  app_ui_present(status);
  assert(has_label(lv_screen_active(), "Sync the clock from a time server"));
  tap_button("Sync time");
  assert(app_ui_action() == APP_UI_NONE);
  lv_obj_t *card = dialog_card();
  assert(find_label(card, "Sync time"));
  assert(find_label(card, "time.cloudflare.com"));
  assert(find_label(card, "firmftp.pool.ntp.org"));
  assert(find_label(card, "Choose a server."));
  assert(lv_obj_is_hidden(find_widget(card, &lv_spinner_class)));
  dialog_fits();
  tap_button("NTP Pool");
  assert(app_ui_action() == APP_UI_SYNC_TIME && app_ui_time_source() == 1);
  tap_button("Cloudflare");
  assert(app_ui_action() == APP_UI_SYNC_TIME && app_ui_time_source() == 0);
  // The controller starts on the first service and walks down to Close.
  tick(1);
  assert(app_ui_action() == APP_UI_SYNC_TIME && app_ui_time_source() == 0);
  tick(128);
  tick(1);
  assert(app_ui_action() == APP_UI_SYNC_TIME && app_ui_time_source() == 1);

  // While a request runs neither service can be chosen, and the focus moves
  // off the disabled buttons so A cannot press one.
  status->time_sources[0].available = status->time_sources[1].available = false;
  status->time_sync_busy = true;
  status->time_phase = APP_UI_TIME_BUSY;
  status->time_source = 1;
  strcpy(status->time_sync_status, "Contacting time server...");
  app_ui_present(status);
  assert(find_label(card, "NTP Pool: Contacting time server..."));
  assert(!lv_obj_is_hidden(find_widget(card, &lv_spinner_class)));
  tap_button("Cloudflare");
  assert(app_ui_action() == APP_UI_NONE);
  dialog_fits();

  status->time_sync_busy = false;
  status->time_phase = APP_UI_TIME_FAILED;
  strcpy(status->time_sync_status, "Time sync timed out; try again");
  app_ui_present(status);
  assert(find_label(card, "NTP Pool: Time sync timed out; try again"));
  assert(lv_obj_is_hidden(find_widget(card, &lv_spinner_class)));
  assert(!find_label(card, LV_SYMBOL_OK));
  dialog_fits();

  status->time_phase = APP_UI_TIME_SYNCED;
  strcpy(status->time_sync_status, "Clock synced");
  app_ui_present(status);
  assert(find_label(card, "Clock synced using NTP Pool"));
  // Only the service that answered is marked.
  lv_obj_t *mark = find_label(card, LV_SYMBOL_OK);
  assert(mark && lv_obj_get_parent(mark) == lv_obj_get_parent(find_label(
                                                card, "firmftp.pool.ntp.org")));
  dialog_fits();
  tick(1);  // Focus had moved to Close.
  assert(app_ui_action() == APP_UI_NONE);
  assert(!has_label(lv_screen_active(), "firmftp.pool.ntp.org"));
  assert(has_label(lv_screen_active(), "Clock synced using NTP Pool"));

  // Reopening starts on the service used last, once it is available again.
  status->time_sources[0].available = status->time_sources[1].available = true;
  app_ui_present(status);
  tap_button("Sync time");
  tick(1);
  assert(app_ui_action() == APP_UI_SYNC_TIME && app_ui_time_source() == 1);
  // Offline there is nothing to choose.
  status->ready = false;
  status->time_sources[0].available = status->time_sources[1].available = false;
  app_ui_present(status);
  assert(find_label(dialog_card(), "Connect to Wi-Fi to sync the clock."));
  dialog_fits();
  tick(2);
  status->ready = true;
  status->time_sources[0].available = status->time_sources[1].available = true;
  status->time_phase = APP_UI_TIME_IDLE;
  status->time_sync_status[0] = 0;
  app_ui_present(status);
}

// Server details is three pages of tiles. Left/Right and the page switches
// turn them, nothing scrolls, and extreme values stay inside their tiles.
static void server_dialog(const AppUiSnapshot *original,
                          AppUiSystemStatus *system) {
  AppUiSnapshot status = *original;
  AppUiSystemStatus saved_system = *system;
  system->storage_total_valid = system->storage_used_valid = true;
  system->storage_total_bytes = 32ull << 30;
  system->storage_used_bytes = 12ull << 30;
  system->wifi = APP_UI_WIFI_CONNECTED;
  system->signal_valid = true;
  system->signal_dbm = -61;
  app_ui_system_present(system);
  status.client_count = 3;
  status.clients[1].transferring = true;
  strcpy(status.guidance, "Use any FTP client.\nFiles are protected.");
  app_ui_present(&status);
  tap_button("Server details");
  lv_obj_t *card = dialog_card();
  assert(find_label(card, "Shared folder") && find_label(card, "sd:/"));
  assert(find_label(card, "Ready to connect"));
  assert(find_label(card, status.guidance));
  assert(find_label(card, "Protected"));
  assert(find_label(card, "3 open, 1 busy"));
  assert(find_label(card, "20.0 GiB free"));
  assert(find_label(card, LV_SYMBOL_OK));
  dialog_fits();
  status.battery_locked = true;
  app_ui_present(&status);
  assert(find_label(card, "Locked: low battery"));
  status.battery_locked = false;
  status.writes_allowed = true;
  app_ui_present(&status);
  assert(find_label(card, "Allowed"));
  status.writes_allowed = false;
  status.ready = false;
  status.failed = true;
  strcpy(status.status, "Wi-Fi firmware unavailable");
  strcpy(status.guidance,
         "Open Server details for the error.\nSee the firmware setup guide.");
  app_ui_present(&status);
  assert(find_label(card, LV_SYMBOL_WARNING));
  assert(find_label(card, status.guidance));
  dialog_fits();
  status.failed = false;
  app_ui_present(&status);
  assert(find_label(card, LV_SYMBOL_REFRESH));
  status = *original;
  app_ui_present(&status);

  tick(16);  // Right: Network.
  assert(find_label(card, "Wi-Fi network"));
  assert(find_label(card, "Example Wi-Fi") && find_label(card, "192.0.2.10"));
  assert(find_label(card, "2121") && find_label(card, "firmftp.local"));
  assert(find_label(card, "-61 dBm"));
  assert(!find_label(card, "Shared folder"));
  dialog_fits();
  system->signal_valid = false;
  app_ui_system_present(system);
  app_ui_present(&status);
  assert(find_label(card, "Unknown"));
  system->signal_valid = true;
  app_ui_system_present(system);
  memset(status.network, 'W', sizeof(status.network) - 1);
  memset(status.hostname, 'W', sizeof(status.hostname) - 1);
  strcpy(status.address, "255.255.255.255");
  status.port = 65535;
  app_ui_present(&status);
  dialog_fits();
  shown_whole("255.255.255.255");
  status.ready = false;
  status.hostname[0] = status.network[0] = 0;
  app_ui_present(&status);
  assert(find_label(card, "Not selected") && find_label(card, "Not connected"));
  assert(find_label(card, "Not announced"));
  status = *original;
  app_ui_present(&status);

  tick(16);  // Right: About.
  assert(find_label(card, "Build") && find_label(card, status.build));
  assert(find_label(card, FIRMFTP_VERSION));
  assert(find_label(card, "FTP SERVING") && find_label(card, "OK"));
  assert(find_label(card, "Last step") && find_label(card, "FTP"));
  shown_whole(status.build);
  dialog_fits();
  memset(status.build, 'W', sizeof(status.build) - 1);
  memset(status.stage, 'W', sizeof(status.stage) - 1);
  memset(status.radio, 'W', sizeof(status.radio) - 1);
  memset(status.last_step, 'W', sizeof(status.last_step) - 1);
  status.stage_result = UINT32_MAX;
  app_ui_present(&status);
  dialog_fits();
  shown_whole("4294967295");
  status = *original;
  app_ui_present(&status);
  tick(16);  // The last page does not wrap around.
  assert(find_label(card, "Build"));
  tick(32);
  assert(find_label(card, "Wi-Fi network"));
  tick(32);
  tick(32);  // Nor does the first.
  assert(find_label(card, "Shared folder"));
  // Touch reaches any page directly; the open page's switch is filled.
  tap_button("About");
  assert(find_label(card, "Build") && !find_label(card, "Shared folder"));
  assert(lv_obj_has_state(lv_obj_get_parent(find_label(card, "About")),
                          LV_STATE_CHECKED));
  assert(!lv_obj_has_state(lv_obj_get_parent(find_label(card, "Status")),
                           LV_STATE_CHECKED));
  tap_button("Status");
  assert(find_label(card, "Shared folder"));
  assert(app_ui_action() == APP_UI_NONE);
  // Up and Down do nothing, and A activates Close from any page.
  tick(64);
  tick(128);
  tick(16);
  tick(1);
  assert(!has_label(lv_screen_active(), "Wi-Fi network"));
  assert(app_ui_action() == APP_UI_NONE);
  // Each opening starts on Status.
  tap_button("Server details");
  assert(find_label(dialog_card(), "Shared folder"));
  tick(2);
  assert(!has_label(lv_screen_active(), "Shared folder"));
  *system = saved_system;
  app_ui_system_present(system);
}

static void progress_tests(const AppUiSnapshot *original) {
  AppUiSnapshot snapshot = *original;
  snapshot.time_sync_busy = true;
  app_ui_present(&snapshot);
  tap(195, 218);
  lv_obj_t *spinner = find_widget(lv_screen_active(), &lv_spinner_class);
  assert(spinner && !lv_obj_is_hidden(spinner));
  snapshot.time_sync_busy = false;
  app_ui_present(&snapshot);
  assert(lv_obj_is_hidden(spinner));
  snapshot.update_check_available = true;
  snapshot.update_busy = true;
  snapshot.update_received_bytes = 500;
  snapshot.update_total_bytes = 1000;
  app_ui_present(&snapshot);
  tap_button("Check for updates");
  assert(app_ui_action() == APP_UI_CHECK_UPDATE);
  lv_obj_t *card =
      lv_obj_get_parent(find_label(lv_screen_active(), "Software update"));
  spinner = find_widget(card, &lv_spinner_class);
  lv_obj_t *bar = find_widget(card, &lv_bar_class);
  assert(spinner && !lv_obj_is_hidden(spinner));
  assert(bar && !lv_obj_is_hidden(bar) && lv_bar_get_value(bar) == 50);
  snapshot.update_received_bytes = 2000;
  app_ui_present(&snapshot);
  assert(lv_bar_get_value(bar) == 100);
  snapshot.update_total_bytes = 0;
  snapshot.update_busy = false;
  app_ui_present(&snapshot);
  assert(lv_obj_is_hidden(spinner) && lv_obj_is_hidden(bar));
  snapshot.update_install_available = true;
  snapshot.update_path[0] = 0;
  strcpy(
      snapshot.update_status,
      "Version 99.0.0. Launch file unavailable. Save to default Luma payload? "
      "Any existing file will be replaced.");
  app_ui_present(&snapshot);
  lv_obj_t *body = find_label(card, snapshot.update_status);
  assert(body && find_label(card, "Download"));
  assert(find_label(card, FIRMFTP_VERSION));
  dialog_fits();
  // Each phase has its own heading and icon. The install path, which may be
  // long, is never listed; the longest messages still fit.
  snapshot.update_phase = APP_UI_UPDATE_AVAILABLE;
  strcpy(snapshot.update_version, "99.0.0");
  strcpy(snapshot.update_path, "sdmc:/luma/payloads/firmftp.firm");
  strcpy(snapshot.update_status,
         "Version 99.0.0 is available. Install this update?");
  app_ui_present(&snapshot);
  assert(find_label(card, "Update available") && find_label(card, "99.0.0"));
  assert(find_label(card, LV_SYMBOL_DOWNLOAD));
  assert(find_label(card, "Install update"));
  assert(!find_label(card, snapshot.update_path));
  dialog_fits();
  snapshot.update_install_available = false;
  snapshot.update_busy = true;
  snapshot.update_phase = APP_UI_UPDATE_DOWNLOADING;
  snapshot.update_received_bytes = 512 * 1024;
  snapshot.update_total_bytes = 2 * 1024 * 1024;
  strcpy(snapshot.update_status, "Downloading 99.0.0...");
  app_ui_present(&snapshot);
  assert(find_label(card, "Downloading"));
  assert(find_label(card, "25%   512.0 KiB of 2.0 MiB"));
  assert(!find_label(card, LV_SYMBOL_DOWNLOAD));  // The spinner replaces it.
  assert(lv_bar_get_value(bar) == 25);
  dialog_fits();
  snapshot.update_busy = false;
  snapshot.update_total_bytes = snapshot.update_received_bytes = 0;
  snapshot.update_phase = APP_UI_UPDATE_FAILED;
  memset(snapshot.update_status, 'W', sizeof(snapshot.update_status) - 1);
  app_ui_present(&snapshot);
  assert(find_label(card, "Update failed") &&
         find_label(card, LV_SYMBOL_WARNING));
  assert(lv_obj_is_hidden(bar));
  dialog_fits();
  snapshot.update_phase = APP_UI_UPDATE_CURRENT;
  strcpy(snapshot.update_version, FIRMFTP_VERSION);
  strcpy(snapshot.update_status, "You have the latest version.");
  app_ui_present(&snapshot);
  assert(find_label(card, "Up to date") && find_label(card, LV_SYMBOL_OK));
  snapshot.update_phase = APP_UI_UPDATE_INSTALLED;
  strcpy(snapshot.update_status,
         "Update installed. Power off, then launch firmftp again.");
  app_ui_present(&snapshot);
  assert(find_label(card, "Update installed"));
  dialog_fits();
  snapshot.update_phase = APP_UI_UPDATE_IDLE;
  snapshot.update_version[0] = snapshot.update_status[0] = 0;
  app_ui_present(&snapshot);
  assert(find_label(card, "Not checked"));
  assert(find_label(card, "Choose Check again to look for a new version."));

  tick(2);
  assert(app_ui_action() == APP_UI_CANCEL_UPDATE);
  app_ui_present(original);
}

// A callback registered after the application callback must still see the old
// controls alive. Page construction/deletion belongs after event dispatch.
static void page_switch_unwound(lv_event_t *event) {
  lv_obj_t *old_page = lv_event_get_user_data(event);
  assert(lv_obj_get_child_count(old_page) > 0);
}

int main(int argc, char **argv) {
  assert(app_ui_init(flush, milliseconds));
  lv_obj_t *connect_tab =
      lv_obj_get_parent(find_label(lv_screen_active(), "Connect"));
  lv_obj_t *tab_bar = lv_obj_get_parent(connect_tab);
  assert(lv_obj_get_parent(lv_obj_get_parent(
             find_label(lv_screen_active(), "Transfers"))) == tab_bar);
  assert(lv_obj_get_parent(lv_obj_get_parent(
             find_label(lv_screen_active(), "Server"))) == tab_bar);
  assert(lv_obj_get_style_radius(tab_bar, 0) == 17);
  assert(lv_obj_get_style_border_width(connect_tab, 0) == 0);
  lv_obj_t *tabview = lv_obj_get_parent(tab_bar);
  assert(lv_obj_check_type(tabview, &lv_tabview_class));
  assert(lv_tabview_get_tab_count(tabview) == 4);
  assert(!lv_obj_is_scrollable(lv_tabview_get_content(tabview)));
  assert(lv_obj_has_state(connect_tab, LV_STATE_CHECKED));
  lv_obj_t *transfer_tab = lv_tabview_get_tab_button(tabview, 1);
  lv_obj_add_event_cb(transfer_tab,
                      page_switch_unwound,
                      LV_EVENT_CLICKED,
                      lv_obj_get_child(lv_tabview_get_content(tabview), 0));
  tap(120, 218);
  lv_obj_remove_event_cb(transfer_tab, page_switch_unwound);
  assert(lv_tabview_get_tab_active(tabview) == 1);
  assert(!lv_obj_has_state(connect_tab, LV_STATE_CHECKED));
  // Only the active page owns controls; navigation does not accumulate widgets.
  lv_obj_t *pages = lv_tabview_get_content(tabview);
  assert(lv_obj_get_child_count(lv_obj_get_child(pages, 0)) == 0);
  tap(270, 218);
  lv_obj_t *settings_tabs = lv_obj_get_parent(lv_obj_get_parent(
      lv_obj_get_parent(find_label(lv_screen_active(), "General"))));
  assert(settings_tabs && lv_tabview_get_tab_count(settings_tabs) == 4);
  assert(lv_obj_get_parent(settings_tabs) == lv_screen_active());
  assert(!lv_obj_is_scrollable(lv_tabview_get_content(settings_tabs)));
  assert(lv_tabview_get_tab_active(settings_tabs) == 0);
  app_ui_touch(true, 280, 60);
  tick(0);
  app_ui_touch(true, 40, 60);
  tick(0);
  app_ui_touch(false, 0, 0);
  tick(0);
  assert(lv_tabview_get_tab_active(tabview) == 3);
  assert(lv_tabview_get_tab_active(settings_tabs) == 0);
  tap(40, 42);
  tick(256);  // R wraps back to Connect using the same tabview state.
  assert(lv_tabview_get_tab_active(tabview) == 0);
  assert(lv_obj_has_state(connect_tab, LV_STATE_CHECKED));
  assert(app_ui_log_init(flush_top, default_font));
  char log_rows[APP_UI_LOG_ROWS][LOG_COLUMNS + 1];
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    memset(log_rows[row], 'M', LOG_COLUMNS);
    log_rows[row][LOG_COLUMNS] = 0;
  }
  LogDisplayStatus log_status = {LOG_INFO, LOG_DEBUG, LOG_DISPLAY_FILE_ENABLED};
  app_ui_log_present(&log_status, log_rows, NULL, APP_UI_LOG_ROWS, false);
  tick(0);
  lv_display_t *top_display = lv_display_get_next(NULL);
  while (top_display && top_display == lv_display_get_default()) {
    top_display = lv_display_get_next(top_display);
  }
  assert(top_display);
  lv_obj_t *top_screen = lv_display_get_screen_active(top_display);
  assert(has_label(top_screen, "Activity Log (Info)"));
  assert(has_label(top_screen, "Log File Enabled (Debug)"));
  AppUiSystemStatus system_status = {.battery_valid = true,
                                     .battery_percent = 75,
                                     .clock_valid = true,
                                     .minute_of_day = 19 * 60 + 42,
                                     .storage_total_valid = true,
                                     .storage_used_valid = true,
                                     .storage_used_bytes = 12ull << 30,
                                     .storage_total_bytes = 32ull << 30,
                                     .wifi = APP_UI_WIFI_CONNECTED,
                                     .signal_valid = true,
                                     .signal_dbm = -61};
  app_ui_system_present(&system_status);
  tick(0);
  assert(has_label(top_screen, "19:42"));
  assert(has_label(top_screen, "SD 12.8/34.3 GB"));
  assert(!has_label(top_screen, "Wi-Fi"));
  assert(wifi_cross_visible(top_screen) == false);
  assert(has_label(top_screen, LV_SYMBOL_BATTERY_3) &&
         has_label(top_screen, "75%"));
  system_status.charging = true;
  app_ui_system_present(&system_status);
  assert(has_label(top_screen, LV_SYMBOL_BATTERY_3) &&
         has_label(top_screen, "75%"));
  assert(!has_label(top_screen, LV_SYMBOL_CHARGE));
  lv_obj_t *battery_icon = find_label(top_screen, LV_SYMBOL_BATTERY_3);
  assert(lv_color_to_u32(lv_obj_get_style_text_color(battery_icon, 0)) ==
         lv_color_to_u32(lv_color_hex(0x21834a)));
  assert(lv_color_to_u32(
             lv_obj_get_style_text_color(find_label(top_screen, "75%"), 0)) ==
         lv_color_to_u32(lv_color_hex(0x263e50)));
  system_status.battery_valid = false;
  app_ui_system_present(&system_status);
  assert(has_label(top_screen, LV_SYMBOL_BATTERY_EMPTY) &&
         has_label(top_screen, "--%"));
  system_status.battery_valid = true;
  system_status.charging = false;
  app_ui_system_present(&system_status);
  assert(lv_color_to_u32(lv_obj_get_style_text_color(battery_icon, 0)) ==
         lv_color_to_u32(lv_color_hex(0x263e50)));
  tick(0);
  uint16_t active_signal =
      top_frame[15][lv_obj_get_x(wifi_marker(top_screen)) + 1];
  uint16_t inactive_signal =
      top_frame[10][lv_obj_get_x(wifi_marker(top_screen)) + 13];
  assert(active_signal != inactive_signal);
  labels_fit(top_screen);
  app_ui_log_focus(true);
  tick(0);
  assert(has_label(top_screen,
                   "Up/Down: Scroll / Left: Page Up / Right: Follow Live"));
  labels_fit(top_screen);
  app_ui_log_focus(false);
  assert(
      has_label(top_screen, "L/R: Tabs / D-pad + A: Navigate / SELECT: Logs"));
  AppUiSystemStatus unavailable = {0};
  app_ui_system_present(&unavailable);
  tick(0);
  assert(wifi_cross_visible(top_screen));
  // The marker must actually draw red over the signal area, not merely exist.
  bool red_cross_pixel = false;
  unsigned wifi_left = lv_obj_get_x(wifi_marker(top_screen));
  for (unsigned y = 2; y < 18; ++y) {
    for (unsigned x = wifi_left; x < wifi_left + 15; ++x) {
      uint16_t pixel = top_frame[y][x];
      unsigned red = (pixel >> 11) & 31;
      unsigned green = ((pixel >> 5) & 63) / 2;
      unsigned blue = pixel & 31;
      red_cross_pixel |= red > green * 2 && red > blue * 2;
    }
  }
  assert(red_cross_pixel);
  assert(has_label(top_screen, "--:--"));
  assert(has_label(top_screen, "SD --/--"));
  assert(!has_label(top_screen, "Wi-Fi Off"));
  assert(has_label(top_screen, LV_SYMBOL_BATTERY_EMPTY) &&
         has_label(top_screen, "--%"));
  system_status.wifi = APP_UI_WIFI_CONNECTING;
  system_status.storage_total_bytes = 2ull << 40;
  system_status.storage_used_bytes = system_status.storage_total_bytes - 1;
  system_status.battery_percent = 100;
  app_ui_system_present(&system_status);
  tick(0);
  assert(wifi_cross_visible(top_screen));
  assert(!has_label(top_screen, "Connecting"));
  labels_fit(top_screen);
  system_status.wifi = APP_UI_WIFI_SEARCHING;
  app_ui_system_present(&system_status);
  assert(wifi_cross_visible(top_screen));
  // Missing signal strength is distinct from a disconnected link.
  system_status.wifi = APP_UI_WIFI_CONNECTED;
  system_status.signal_valid = false;
  app_ui_system_present(&system_status);
  tick(0);
  assert(!wifi_cross_visible(top_screen));
  assert(top_frame[15][lv_obj_get_x(wifi_marker(top_screen)) + 1] ==
         inactive_signal);
  system_status.signal_valid = true;
  system_status.storage_total_bytes = 32ull << 30;
  system_status.storage_used_bytes = 12ull << 30;
  system_status.battery_percent = 75;
  app_ui_system_present(&system_status);
  /* Compare the actual donor glyphs throughout the viewport, including a
   * full-width middle row. Skip only the rounded card corners: their empty
   * background pixels are intentionally not white. */
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    for (unsigned y = 0; y < 10; ++y) {
      unsigned inset = row == 0 || row == APP_UI_LOG_ROWS - 1 ? 6 : 0;
      for (unsigned x = inset; x < LOG_COLUMNS * 6 - inset; ++x) {
        bool ink = (default_font['M' * 10 + y] & (0x80u >> (x % 6))) != 0;
        assert((top_frame[35 + row * 10 + y][2 + x] != 0xffff) == ink);
      }
    }
  }
  log_themes(top_screen, &log_status, log_rows);
  // Every minute/percentage, charge mode and unavailable value must fit its
  // fixed slot and leave neighboring indicators anchored in the same place.
  for (unsigned minute = 0; minute < 1440; ++minute) {
    system_status.minute_of_day = minute;
    system_status.battery_percent = minute % 101;
    system_status.charging = minute % 2;
    system_status.clock_valid = minute % 7 != 0;
    system_status.battery_valid = minute % 11 != 0;
    app_ui_system_present(&system_status);
    lv_obj_update_layout(top_screen);
    header_labels_do_not_overlap(top_screen);
  }
  system_status.clock_valid = system_status.battery_valid = true;
  system_status.charging = false;
  // Independent thresholds and file-state changes update without new rows.
  const char *level_titles[] = {"Activity Log (Error)",
                                "Activity Log (Warning)",
                                "Activity Log (Info)",
                                "Activity Log (Debug)"};
  for (unsigned level = LOG_ERROR; level <= LOG_DEBUG; ++level) {
    log_status.display_level = (LogLevel)level;
    app_ui_log_present(&log_status, log_rows, NULL, APP_UI_LOG_ROWS, false);
    assert(has_label(top_screen, level_titles[level]));
    tick(0);
    const uint64_t capacities[] = {888888888ull,
                                   800000000000ull,
                                   999999999ull,
                                   999999999999ull,
                                   UINT64_MAX,
                                   999ull << 20,
                                   1023ull << 20,
                                   99ull << 30,
                                   999ull << 30,
                                   1023ull << 30,
                                   2ull << 40};
    for (unsigned i = 0; i < sizeof(capacities) / sizeof(capacities[0]); ++i) {
      system_status.storage_total_bytes = capacities[i];
      system_status.storage_used_bytes = capacities[i] - 1;
      app_ui_system_present(&system_status);
      tick(0);
      const unsigned percentages[] = {0, 9, 75, 100};
      for (unsigned j = 0; j < sizeof(percentages) / sizeof(percentages[0]);
           ++j) {
        system_status.battery_percent = percentages[j];
        system_status.minute_of_day = j % 2 ? 23 * 60 + 59 : 11 * 60 + 11;
        app_ui_system_present(&system_status);
        tick(0);
        labels_fit(top_screen);
        header_labels_do_not_overlap(top_screen);
        system_status.charging = true;
        app_ui_system_present(&system_status);
        tick(0);
        labels_fit(top_screen);
        header_labels_do_not_overlap(top_screen);
        system_status.charging = false;
      }
    }
    assert(has_label(top_screen, "Log File Enabled (Debug)"));
  }
  log_status.display_level = LOG_INFO;
  const LogDisplayFileState states[] = {LOG_DISPLAY_FILE_DISABLED,
                                        LOG_DISPLAY_FILE_CLOSED,
                                        LOG_DISPLAY_FILE_ERROR};
  const char *state_titles[] = {
      "Log File Disabled", "Log File Closed", "Log File Error"};
  for (unsigned state = 0; state < sizeof(states) / sizeof(states[0]);
       ++state) {
    log_status.file_state = states[state];
    app_ui_log_present(&log_status, log_rows, NULL, APP_UI_LOG_ROWS, false);
    assert(has_label(top_screen, "Activity Log (Info)"));
    assert(has_label(top_screen, state_titles[state]));
    assert(!has_label(top_screen, "Log File Enabled (Debug)"));
  }
  AppUiSnapshot status = {.ready = true, .port = 2121};
  /* A missing configuration does not imply an active scan or a username.
   * Exercise a later transition back to valid values as well as cold startup.
   */
  AppUiSnapshot failed = {0};
  strcpy(failed.status, "Settings unavailable");
  strcpy(failed.guidance,
         "Check 3ds/firmftp/firmftp.ini\non the SD card, then restart.");
  app_ui_present(&failed);
  tick(0);
  assert(has_label(lv_screen_active(), "Wi-Fi  Not selected"));
  assert(!has_label(lv_screen_active(), "Wi-Fi  Searching..."));
  assert(has_label(lv_screen_active(), "Connection status"));
  assert(has_label(lv_screen_active(), failed.status));
  assert(has_label(lv_screen_active(), failed.guidance));
  offline_guidance_fits(&failed);
  tap(80, 181);
  assert(has_label(lv_screen_active(), "Username"));
  assert(has_label(lv_screen_active(), "Not configured"));
  tap(48, 207);
  strcpy(failed.status, "Wi-Fi firmware unavailable");
  strcpy(failed.guidance,
         "Open Server details for the error.\nSee the firmware setup guide.");
  app_ui_present(&failed);
  tick(0);
  offline_guidance_fits(&failed);
  strcpy(failed.status, "Wi-Fi connection failed");
  strcpy(failed.guidance,
         "Check Wi-Fi settings and signal.\nRetrying automatically.");
  app_ui_present(&failed);
  tick(0);
  offline_guidance_fits(&failed);
  assert(!has_label(lv_screen_active(), "User  "));
  strcpy(status.status, "Ready to connect");
  strcpy(status.address, "192.0.2.10");
  strcpy(status.network, "Example Wi-Fi");
  strcpy(status.username, "example");
  strcpy(status.hostname, "firmftp.local");
  strcpy(status.root, "sd:/");
  strcpy(status.build, "firmftp-debug-0123456789ab");
  strcpy(status.stage, "FTP SERVING");
  strcpy(status.radio, "OK");
  strcpy(status.last_step, "FTP");
  strcpy(status.time_sources[0].name, "Cloudflare");
  strcpy(status.time_sources[0].host, "time.cloudflare.com");
  strcpy(status.time_sources[1].name, "NTP Pool");
  strcpy(status.time_sources[1].host, "firmftp.pool.ntp.org");
  app_ui_present(&status);
  tick(0);
  assert(!has_label(lv_screen_active(), "User  example"));
  assert(has_label(lv_screen_active(), "Wi-Fi  Example Wi-Fi"));
  app_ui_present(&failed);
  tick(0);
  assert(!has_label(lv_screen_active(), "User  example"));
  assert(!has_label(lv_screen_active(), "User  "));
  app_ui_present(&status);
  tick(0);
  assert(!app_ui_logs_focused());
  tick(4);
  assert(app_ui_logs_focused());
  tick(4);
  uint16_t before[240][320];
  memcpy(before, frame, sizeof(frame));
  tick(256);
  memcpy(before, frame, sizeof(frame));
  clock_ms += 500;
  app_ui_poll(256, 0, clock_ms);
  assert(
      !memcmp(before, frame, sizeof(frame))); /* Held R does not cycle tabs. */
  tick(512);
  memcpy(before, frame, sizeof(frame));
  /* A opens the default action; right selects Show password inside the modal.
   */
  tick(1);
  assert(has_label(lv_screen_active(), "Login details"));
  assert(!has_label(lv_screen_active(), "Connection details"));
  // Only the username and a fixed-length mask: no address, no password.
  assert(has_label(lv_screen_active(), "Username"));
  assert(find_label(lv_screen_active(), "example"));
  assert(find_label(lv_screen_active(), "E"));
  assert(!find_label(dialog_card(), status.address));
  assert(find_label(lv_screen_active(),
                    LV_SYMBOL_BULLET " " LV_SYMBOL_BULLET " " LV_SYMBOL_BULLET
                                     " " LV_SYMBOL_BULLET " " LV_SYMBOL_BULLET
                                     " " LV_SYMBOL_BULLET " " LV_SYMBOL_BULLET
                                     " " LV_SYMBOL_BULLET));
  tick(16);
  tick(1);
  assert(app_ui_action() == APP_UI_REVEAL);
  assert(app_ui_screenshot(true));
  app_ui_password("disposable-test-value");
  assert(!app_ui_screenshot(true));
  tick(1);  // Default Cancel.
  assert(!app_ui_screenshot(false));
  assert(!has_label(lv_screen_active(), "Save screenshot?"));
  assert(!app_ui_screenshot(true));
  tick(16);
  tick(1);
  assert(app_ui_screenshot(false));
  assert(!app_ui_screenshot(false));
  assert(!has_label(lv_screen_active(), "Save screenshot?"));
  assert(has_label(lv_screen_active(), "Login details"));
  assert(has_label(lv_screen_active(), "example"));
  assert(has_label(lv_screen_active(), "disposable-test-value"));
  tick(0);
  assert(memcmp(before, frame, sizeof(frame)) != 0);
  clock_ms += 30000;
  tick(0);
  assert(memcmp(before, frame, sizeof(frame)) == 0);
  /* Touch takes focus from logs. Disabled writes cannot emit an unlock. */
  tick(4);
  tap(240, 181);
  assert(!app_ui_logs_focused());
  assert(app_ui_action() == APP_UI_NONE);
  status.writes_configured = true;
  status.low_battery = true;
  app_ui_present(&status);
  assert(has_label(lv_screen_active(), "Low battery"));
  status.low_battery = false;
  app_ui_present(&status);
  tick(0);
  memcpy(before, frame, sizeof(frame));
  app_ui_password("hidden-on-close");
  tick(0);
  const char *revealed_login = "hidden-on-close";
  assert(has_label(lv_screen_active(), revealed_login));
  assert(!app_ui_screenshot(true));
  app_ui_screen_off();
  assert(!app_ui_screenshot(false));
  assert(!has_label(lv_screen_active(), "Save screenshot?"));
  assert(app_ui_screenshot(true));
  assert(!memcmp(before, frame, sizeof(frame)));
  tick(0);
  assert(!has_label(lv_screen_active(), revealed_login));
  // Closing the lid in the middle of a tap must never unlock writes.
  app_ui_touch(true, 240, 181);
  tick(0);
  app_ui_screen_off();
  tick(0);
  assert(app_ui_action() == APP_UI_NONE);
  tap(240, 181);
  assert(app_ui_action() == APP_UI_UNLOCK);
  status.writes_allowed = true;
  app_ui_present(&status);
  assert(has_label(lv_screen_active(), "Protect files"));
  tap(240, 181);
  assert(app_ui_action() == APP_UI_LOCK);
  status.always_writable = true;
  app_ui_present(&status);
  assert(has_label(lv_screen_active(), "Writes allowed"));
  tap_button("Writes allowed");
  assert(app_ui_action() == APP_UI_NONE);
  status.always_writable = false;
  status.writes_allowed = false;
  app_ui_present(&status);
  // The low-battery lock replaces the unlock action under either protection
  // setting; charging, not a tap, releases it.
  for (unsigned always = 0; always < 2; ++always) {
    status.always_writable = always;
    status.battery_locked = true;
    app_ui_present(&status);
    assert(has_label(lv_screen_active(), "Charge to unlock"));
    tap_button("Charge to unlock");
    assert(app_ui_action() == APP_UI_NONE);
    tap(240, 181);
    assert(app_ui_action() == APP_UI_NONE);
    status.battery_locked = false;
    app_ui_present(&status);
    assert(!has_label(lv_screen_active(), "Charge to unlock"));
  }
  status.always_writable = false;
  app_ui_present(&status);
  /* Tab activation is immediate and each page remembers its action focus. */
  tap(195, 218);
  status.battery_locked = true;
  app_ui_present(&status);
  assert(has_label(lv_screen_active(),
                   "Battery low: files locked until charging"));
  status.battery_locked = false;
  app_ui_present(&status);
  assert(has_label(lv_screen_active(), "Files protected until unlocked"));
  tap_button("Diagnostics");
  assert(app_ui_action() == APP_UI_DIAGNOSTICS);
  // D-pad follows control positions; edges do not wrap. Both shoulders are
  // inert, and do not emit a diagnostic action.
  tick(256 | 512);
  assert(app_ui_action() == APP_UI_NONE);
  tick(32);
  assert(lv_obj_has_state(
      lv_obj_get_parent(find_label(lv_screen_active(), "Server details")),
      LV_STATE_FOCUSED));
  tick(16);
  tick(128);
  assert(lv_obj_has_state(
      lv_obj_get_parent(find_label(lv_screen_active(), "Power off")),
      LV_STATE_FOCUSED));
  tick(16);
  assert(lv_obj_has_state(
      lv_obj_get_parent(find_label(lv_screen_active(), "Power off")),
      LV_STATE_FOCUSED));
  tick(64);
  assert(lv_obj_has_state(
      lv_obj_get_parent(find_label(lv_screen_active(), "Diagnostics")),
      LV_STATE_FOCUSED));
  tick(512);
  tick(512);
  tick(256);
  tick(256);
  tick(1);
  assert(app_ui_action() == APP_UI_DIAGNOSTICS);
  tap(80, 170);
  assert(app_ui_action() == APP_UI_NONE);
  assert(!has_label(lv_screen_active(), "Stop server"));
  assert(has_label(lv_screen_active(), "Sync time"));
  time_dialog(&status);
  server_dialog(&status, &system_status);
  tap_button("Power off");
  assert(app_ui_action() == APP_UI_SHUTDOWN);
  status.update_check_available = true;
  app_ui_present(&status);
  tap_button("Check for updates");
  assert(app_ui_action() == APP_UI_CHECK_UPDATE);
  assert(has_label(lv_screen_active(), "Software update"));
  status.update_check_available = false;
  strcpy(status.update_status, "Checking for updates...");
  app_ui_present(&status);
  tap_button("Check again");
  assert(app_ui_action() == APP_UI_NONE);
  status.update_install_available = true;
  strcpy(status.update_status,
         "Version 2.0.0 is available. Install this update?");
  strcpy(status.update_path, "sdmc:/luma/payloads/firmftp.firm");
  app_ui_present(&status);
  tap_button("Install update");
  assert(app_ui_action() == APP_UI_INSTALL_UPDATE);
  tick(2);
  assert(app_ui_action() == APP_UI_CANCEL_UPDATE);
  tap_button("Power off");
  assert(app_ui_action() == APP_UI_SHUTDOWN);
  /* Tab updates must not reset keyboard focus every 250 ms. */
  app_ui_present(&status);
  tick(1);
  assert(app_ui_action() == APP_UI_SHUTDOWN);
  /* Shutdown cannot be overwritten by an unlock queued in the same poll.
   */
  tap(240, 170);
  tap(50, 218);
  tap(240, 181);
  assert(app_ui_action() == APP_UI_SHUTDOWN);
  tap(50, 218);  // Resume UI testing after consuming the shutdown action.
  /* Background taps neither close a dialog nor activate the page beneath it. */
  tap(80, 181);
  tap(160, 100);
  tap_button("Show password");
  assert(app_ui_action() == APP_UI_REVEAL);
  tap(48, 207);
  assert(app_ui_action() == APP_UI_NONE);
  // B closes a dialog, while shoulders close it (and hide passwords) before
  // switching tabs. Either shoulder also returns log focus to the dashboard.
  tap(80, 181);
  tick(2);
  assert(!has_label(lv_screen_active(), "Username"));
  tick(1);
  tick(16);
  tick(1);
  assert(app_ui_action() == APP_UI_REVEAL);
  app_ui_password("tab-change-secret");
  tick(256);
  assert(!has_label(lv_screen_active(), "tab-change-secret"));
  tick(512);
  tick(4);
  assert(app_ui_logs_focused());
  tick(256);
  assert(!app_ui_logs_focused());
  tick(512);
  /* Offline details remain usable, but revealing a password is disabled. */
  status.ready = false;
  app_ui_present(&status);
  tap(80, 181);
  uint16_t details[240][320];
  memcpy(details, frame, sizeof(frame));
  app_ui_present(&status);
  tick(0);
  assert(memcmp(details, frame, sizeof(frame)) == 0);
  tap_button("Show password");
  assert(app_ui_action() == APP_UI_NONE);
  tap(48, 207);
  assert(memcmp(details, frame, sizeof(frame)) != 0);
  status.ready = true;
  app_ui_present(&status);
  app_ui_password("disposable-test-value");
  tick(0);
  memcpy(details, frame, sizeof(frame));
  status.ready = false;
  app_ui_present(&status);
  tick(0);
  assert(memcmp(details, frame, sizeof(frame)) != 0);
  status.ready = true;
  app_ui_present(&status);
  tick(0);
  tap(80, 181);
  tap_button("QR code");
  assert(has_label(lv_screen_active(), "FTP address"));
  assert(app_ui_screenshot(true));
  assert(!has_label(lv_screen_active(), "QR with login"));
  tick(2);
  app_ui_password("p@ss:/% word");
  tick(0);
  clock_ms += 20000;
  tap_button("QR with login");
  assert(has_label(lv_screen_active(), "FTP login"));
  assert(!app_ui_screenshot(true));
  tap_button("Save");
  assert(app_ui_screenshot(false));
  assert(!app_ui_screenshot(true));
  clock_ms += 10000;
  tick(0);
  assert(!has_label(lv_screen_active(), "FTP login"));
  assert(!has_label(lv_screen_active(), "Save screenshot?"));
  assert(!app_ui_screenshot(false));
  status.client_count = 2;
  status.clients[0] = (AppUiTransfer){.slot = 2, .session_id = 123};
  status.clients[1] = (AppUiTransfer){.slot = 5, .session_id = 456};
  app_ui_present(&status);
  tap(120, 218);
  tap(110, 80);
  assert(has_label(lv_screen_active(), "Disconnect client?"));
  tick(1);  // Cancel is the default.
  assert(app_ui_action() == APP_UI_NONE);
  tick(128);
  tick(1);
  tap_button("Disconnect");
  unsigned slot;
  assert(app_ui_action() == APP_UI_DISCONNECT);
  assert(app_ui_disconnect_target(&slot) == 456 && slot == 5);
  tick(1);
  status.clients[1].session_id++;
  app_ui_present(&status);
  assert(!has_label(lv_screen_active(), "Disconnect client?"));
  tap(50, 218);
  status.client_count = 0;
  app_ui_present(&status);
  scroll_boundaries(&status);
  memcpy(before, frame, sizeof(frame));
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    snprintf(log_rows[row],
             sizeof(log_rows[row]),
             "[00:00:%02u][I] network: Example activity %u",
             row,
             row);
  }
  log_status.file_state = LOG_DISPLAY_FILE_DISABLED;
  app_ui_log_present(&log_status, log_rows, NULL, APP_UI_LOG_ROWS, true);
  tick(0);
  assert(!memcmp(before, frame, sizeof(frame)));
  AppUiSettings settings = {
      .values = {.brightness = 0.4f,
                 .screen_timeout_seconds = 300,
                 .passive_first = 50010,
                 .passive_last = 50073,
                 .display_level = 2,
                 .file_level = 3,
                 .port = 2121,
                 .mdns_hostname = "firmftp",
                 .log_file_max_bytes = 1048576,
                 .log_keep_files = 8,
                 .write_protect = 1,
                 .max_sessions = 4,
                 .scrollback_bytes = 196608,
                 .low_battery_lock = 1,
                 .critical_battery_drain = 1},
      .brightness = {16, 142, true},
      .available = true,
  };
  strcpy(settings.status, "No unsaved changes.");
  app_ui_settings_present(&settings);
  tap(270, 218);
  assert(has_label(lv_screen_active(), "Brightness 40%"));
  assert(has_label(lv_screen_active(), "UTC+00:00 (fixed offset)"));
  tap_button("Screen off: 5 min");
  SettingsValues timeout_edit;
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&timeout_edit) &&
         timeout_edit.screen_timeout_seconds == 600);
  settings.values = timeout_edit;
  app_ui_settings_present(&settings);
  assert(has_label(lv_screen_active(), "Screen off: 10 min"));
  tick(1);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&timeout_edit) &&
         timeout_edit.screen_timeout_seconds == 0);
  settings.values = timeout_edit;
  app_ui_settings_present(&settings);
  assert(has_label(lv_screen_active(), "Screen off: Never"));
  settings.values.screen_timeout_seconds = 300;
  app_ui_settings_present(&settings);
  const int32_t offsets[] = {-480, 345, -840, 840};
  const char *offset_names[] = {"UTC-08:00 (fixed offset)",
                                "UTC+05:45 (fixed offset)",
                                "UTC-14:00 (fixed offset)",
                                "UTC+14:00 (fixed offset)"};
  for (unsigned i = 0; i < 4; ++i) {
    settings.values.timezone_offset_minutes = offsets[i];
    app_ui_settings_present(&settings);
    assert(has_label(lv_screen_active(), offset_names[i]));
  }
  settings.values.timezone_offset_minutes = 0;
  strcpy(settings.values.timezone, "America/Argentina/ComodRivadavia");
  app_ui_settings_present(&settings);
  lv_obj_update_layout(lv_screen_active());
  lv_obj_t *zone_label =
      find_label(lv_screen_active(), settings.values.timezone);
  assert(zone_label && lv_obj_get_width(zone_label) <= 296);
  lv_point_t zone_extent;
  lv_text_get_size(&zone_extent,
                   settings.values.timezone,
                   lv_obj_get_style_text_font(zone_label, 0),
                   0,
                   0,
                   LV_COORD_MAX,
                   LV_TEXT_FLAG_NONE);
  assert(zone_extent.x <= lv_obj_get_width(zone_label));
  assert(!has_label(lv_screen_active(), "UTC+00:00 (fixed offset)"));
  settings.values.timezone[0] = 0;
  app_ui_settings_present(&settings);

  assert(!has_label(lv_screen_active(), "Display: Info"));
  tap_button("Save settings");
  assert(app_ui_action() == APP_UI_NONE);
  tap_button("Logs");
  lv_obj_t *display_choice = open_level("Display: Info");
  lv_obj_t *other_choice = open_level("File: Debug");
  assert(!lv_dropdown_is_open(display_choice));
  tick(2);
  assert(!lv_dropdown_is_open(other_choice));
  display_choice = open_level("Display: Info");
  tick(128);
  // A periodic settings snapshot must preserve an open list's highlight.
  app_ui_settings_present(&settings);
  assert(lv_dropdown_get_selected(display_choice) == 3);
  tick(2);
  assert(!lv_dropdown_is_open(display_choice));
  assert(app_ui_action() == APP_UI_NONE);
  assert(lv_dropdown_get_selected(display_choice) == 2);
  tick(1);  // A reopens the focused dropdown.
  assert(lv_dropdown_is_open(display_choice));
  tick(128);
  tick(1);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  SettingsValues selected_levels;
  assert(app_ui_take_settings(&selected_levels) &&
         selected_levels.display_level == 3);
  assert(has_label(lv_screen_active(), "On screen"));
  assert(has_label(lv_screen_active(), "On SD card"));
  // Longer labels must still fit with the largest supported size values.
  settings.values.scrollback_bytes = LOG_SCROLLBACK_MAX;
  settings.values.log_file_max_bytes = LOG_FILE_MAX_BYTES;
  app_ui_settings_present(&settings);
  lv_obj_update_layout(lv_screen_active());
  const char *size_labels[] = {"File size: 16.0 MiB"};
  for (unsigned i = 0; i < 1; ++i) {
    lv_obj_t *label = find_label(lv_screen_active(), size_labels[i]);
    assert(label);
    lv_obj_t *button = lv_obj_get_parent(label);
    assert(lv_obj_get_width(label) <= lv_obj_get_width(button) - 8);
    assert(lv_obj_get_height(label) <= lv_obj_get_height(button) - 4);
  }
  settings.values.scrollback_bytes = 196608;
  settings.values.log_file_max_bytes = 1048576;
  app_ui_settings_present(&settings);
  dropdown_selection_clipped(&settings);
  log_appearance(&settings);
  open_level("File: Debug");
  tick(64);
  tick(64);
  tick(64);
  tick(1);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&selected_levels) &&
         selected_levels.file_level == 0);
  lv_obj_t *file_switch = find_widget(lv_screen_active(), &lv_switch_class);
  assert(file_switch && !lv_obj_has_state(file_switch, LV_STATE_CHECKED));
  // Tap the switch itself; the containing row must toggle exactly once.
  lv_area_t switch_bounds;
  lv_obj_get_coords(file_switch, &switch_bounds);
  tap((switch_bounds.x1 + switch_bounds.x2) / 2,
      (switch_bounds.y1 + switch_bounds.y2) / 2);
  assert(app_ui_action() == APP_UI_FILE_TOGGLE);
  settings.values.log_file = true;
  app_ui_settings_present(&settings);
  assert(lv_obj_has_state(file_switch, LV_STATE_CHECKED));
  settings.values.log_file = false;
  app_ui_settings_present(&settings);
  // Touch selection uses LVGL's real option hit testing.
  lv_obj_t *choice;
  for (unsigned file = 0; file < 2; ++file) {
    for (unsigned option = 0; option < 4; ++option) {
      choice = open_level(file ? "File: Debug" : "Display: Info");
      lv_obj_t *list = lv_dropdown_get_list(choice);
      lv_obj_update_layout(list);
      lv_obj_t *options = find_widget(list, &lv_label_class);
      lv_area_t bounds;
      lv_obj_get_coords(options, &bounds);
      int row_height = lv_obj_get_style_text_font(list, 0)->line_height +
                       lv_obj_get_style_text_line_space(list, 0);
      tap(bounds.x1 + 15, bounds.y1 + option * row_height + 5);
      assert(!lv_dropdown_is_open(choice));
      assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
      assert(app_ui_take_settings(&selected_levels));
      assert((file ? selected_levels.file_level
                   : selected_levels.display_level) == option);
      app_ui_settings_present(&settings);
    }
  }
  settings.dirty = true;
  strcpy(settings.status, "Unsaved changes.\nActive now; save to keep.");
  app_ui_settings_present(&settings);
  tap_button("Save settings");
  assert(app_ui_action() == APP_UI_SAVE_SETTINGS);
  choice = open_level("Display: Info");
  settings.saving = true;
  app_ui_settings_present(&settings);
  assert(!lv_dropdown_is_open(choice));
  tap_button("+");
  tap_button("-");
  tap_button("File log: Off");
  tap_button("Saving...");
  assert(app_ui_action() == APP_UI_NONE);
  settings.saving = false;
  settings.values.brightness = 0.0f;
  app_ui_settings_present(&settings);
  tap_button("General");
  lv_obj_t *slider = find_slider(lv_screen_active());
  assert(slider);
  lv_area_t slider_bounds;
  lv_obj_get_coords(slider, &slider_bounds);
  tap(slider_bounds.x1, (slider_bounds.y1 + slider_bounds.y2) / 2);
  app_ui_action();
  SettingsValues slider_edit;
  app_ui_take_settings(&slider_edit);
  assert(lv_obj_has_state(slider, LV_STATE_FOCUSED));
  tick(32);  // Left clamps at zero without staging a redundant edit.
  assert(app_ui_action() == APP_UI_NONE);
  tick(16);  // Right adjusts by one percentage point.
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&slider_edit) && slider_edit.brightness == 0.01f);
  clock_ms += 399;
  app_ui_poll(16, 0, clock_ms);
  assert(app_ui_action() == APP_UI_NONE);
  clock_ms += 1;
  app_ui_poll(16, 0, clock_ms);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&slider_edit) && slider_edit.brightness == 0.02f);
  clock_ms += 90;
  app_ui_poll(16, 0, clock_ms);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&slider_edit) && slider_edit.brightness == 0.03f);
  settings.values.brightness = 1.0f;
  app_ui_settings_present(&settings);
  tick(16);
  assert(app_ui_action() == APP_UI_NONE);
  tick(32);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&slider_edit) && slider_edit.brightness == 0.99f);
  tick(64);  // Up leaves the slider; Down returns to it.
  assert(!lv_obj_has_state(slider, LV_STATE_FOCUSED));
  tick(128);
  assert(lv_obj_has_state(slider, LV_STATE_FOCUSED));
  tick(128);  // Down reaches the remaining General control, Timezone.
  assert(lv_obj_has_state(
      lv_obj_get_parent(find_label(lv_screen_active(), "Timezone")),
      LV_STATE_FOCUSED));
  settings.values.brightness = 0.4f;
  settings.saving = true;
  app_ui_settings_present(&settings);
  tap(slider_bounds.x2, (slider_bounds.y1 + slider_bounds.y2) / 2);
  tick(16);
  assert(app_ui_action() == APP_UI_NONE);
  assert(lv_slider_get_value(slider) == 40);
  settings.saving = false;
  app_ui_settings_present(&settings);
  assert(!has_label(lv_screen_active(), "Performance boost (New models only)"));
  settings.performance_control = true;
  settings.values.new3ds_boost = 1;
  app_ui_settings_present(&settings);
  tick(0);
  tap_button("Performance boost (New models only)");
  SettingsValues mode_edit;
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&mode_edit) && mode_edit.new3ds_boost == 0);
  settings.values = mode_edit;
  app_ui_settings_present(&settings);
  assert(has_label(lv_screen_active(), "Performance boost (New models only)"));
  tick(1);
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&mode_edit) && mode_edit.new3ds_boost == 1);
  settings.performance_control = false;
  app_ui_settings_present(&settings);
  tick(0);
  keyboard_tests();
  extra_settings_tests();
  ftp_restart_confirmation(&settings);
  shutdown_confirmation(&settings);
  progress_tests(&status);
  tap(50, 218);
  if (argc > 3) {
    if (!strcmp(argv[3], "screenshot-prompt")) {
      app_ui_password("example-password");
      assert(!app_ui_screenshot(true));
    }
    if (!strcmp(argv[3], "shutdown")) {
      tap(195, 218);
      tap_button("Power off");
    }
    if (!strcmp(argv[3], "power-press") || !strcmp(argv[3], "power-transfer") ||
        !strcmp(argv[3], "power-press-dirty")) {
      settings.dirty = !strcmp(argv[3], "power-press-dirty");
      settings.saving = false;
      app_ui_settings_present(&settings);
      app_ui_power_pressed(strcmp(argv[3], "power-press") != 0);
    }
    if (!strcmp(argv[3], "keyboard")) {
      tap(270, 218);
      tap_button("FTP");
      tap_button("Login");
      tap_button("Password");
    }
    if (!strcmp(argv[3], "settings-size")) {
      tap(270, 218);
      tap_button("Logs");
      tap_button("File size: 1.0 MiB");
    }
    if (!strcmp(argv[3], "settings-history")) {
      tap(270, 218);
      tap_button("Logs");
      tap_button("Appearance");
      tap_button("Screen log: 192 KiB");
    }
    if (!strcmp(argv[3], "settings-count")) {
      tap(270, 218);
      tap_button("Logs");
      tap_button("+");
    }
    if (!strcmp(argv[3], "timezone-map") || !strcmp(argv[3], "timezone-zoom")) {
      tap(270, 218);
      tap_button("General");
      tap_button("Timezone");
      tap(64, 78);
      if (!strcmp(argv[3], "timezone-zoom")) {
        tap_button("+");
        tap_button("+");
      }
    }
    if (!strcmp(argv[3], "settings-zone")) {
      tap(270, 218);
      tap_button("General");
      tap_button("Timezone");
      tap_button("All zones");
      tap_button("America/");
    }
    if (!strcmp(argv[3], "settings-login")) {
      tap(270, 218);
      tap_button("FTP");
      tap_button("Login");
    }
    if (!strcmp(argv[3], "settings") || !strcmp(argv[3], "settings-new")) {
      settings.performance_control = !strcmp(argv[3], "settings-new");
      settings.values.new3ds_boost = 1;
      strcpy(settings.values.timezone, "America/Los_Angeles");
      strcpy(settings.status, "Unsaved changes.\nSave to apply.");
      app_ui_settings_present(&settings);
      tap(270, 218);
      tap_button("General");
    }
    if (!strcmp(argv[3], "settings-ftp")) {
      tap(270, 218);
      tap_button("FTP");
    }
    if (!strcmp(argv[3], "settings-ports")) {
      tap(270, 218);
      tap_button("FTP");
      tap_button("Data ports");
    }
    if (!strcmp(argv[3], "settings-files")) {
      tap(270, 218);
      tap_button("Files");
    }
    if (!strcmp(argv[3], "settings-log")) {
      tap(270, 218);
      tap_button("Logs");
    }
    if (!strcmp(argv[3], "settings-choices")) {
      tap(270, 218);
      tap_button("Logs");
      open_level("Display: Info");
    }
    if (!strcmp(argv[3], "settings-choices-last")) {
      // The last option selected: its highlight meets the rounded corners.
      tap(270, 218);
      tap_button("Logs");
      open_level("File: Debug");
    }
    if (!strcmp(argv[3], "settings-port")) {
      tap(270, 218);
      tap_button("FTP");
      tap_button("Port: 2121");
    }
    if (!strcmp(argv[3], "charging")) {
      system_status.battery_valid = true;
      system_status.battery_percent = 75;
      system_status.charging = true;
      app_ui_system_present(&system_status);
    }
    if (!strcmp(argv[3], "server") || !strcmp(argv[3], "update")) {
      status.update_check_available = true;
      app_ui_present(&status);
      tap(195, 218);
    }
    if (!strcmp(argv[3], "update")) {
      status.update_install_available = true;
      status.update_phase = APP_UI_UPDATE_AVAILABLE;
      strcpy(status.update_version, "1.5.0");
      strcpy(status.update_status,
             "Version 1.5.0 is available. Install this update?");
      strcpy(status.update_path, "sdmc:/luma/payloads/firmftp.firm");
      app_ui_present(&status);
      tap_button("Check for updates");
    }
    if (!strncmp(argv[3], "update-", 7)) {
      // Earlier checks leave an offered update behind; start from none.
      status.update_install_available = status.update_busy = false;
      status.update_path[0] = status.update_version[0] = 0;
      status.update_received_bytes = status.update_total_bytes = 0;
      status.update_check_available = true;
      if (!strcmp(argv[3], "update-download")) {
        status.update_check_available = false;
        status.update_busy = true;
        status.update_phase = APP_UI_UPDATE_DOWNLOADING;
        status.update_received_bytes = 860 * 1024;
        status.update_total_bytes = 1905 * 1024;
        strcpy(status.update_version, "1.5.0");
        strcpy(status.update_status, "Downloading 1.5.0...");
      } else if (!strcmp(argv[3], "update-current")) {
        status.update_phase = APP_UI_UPDATE_CURRENT;
        strcpy(status.update_version, FIRMFTP_VERSION);
        strcpy(status.update_status, "You have the latest version.");
      } else if (!strcmp(argv[3], "update-failed")) {
        status.update_phase = APP_UI_UPDATE_FAILED;
        strcpy(status.update_status,
               "Could not start HTTPS; sync the clock and retry");
      } else if (!strcmp(argv[3], "update-checking")) {
        status.update_check_available = false;
        status.update_busy = true;
        status.update_phase = APP_UI_UPDATE_CHECKING;
        strcpy(status.update_status, "Checking for updates...");
      } else {
        status.update_install_available = true;
        status.update_phase = APP_UI_UPDATE_AVAILABLE;
        strcpy(status.update_version, "1.5.0");
        strcpy(status.update_status,
               !strcmp(argv[3], "update-fallback")
                   ? "Version 1.5.0. Launch file unavailable. Save to "
                     "default Luma payload? Any existing file will be "
                     "replaced."
                   : "Version 1.5.0 is available. Install this update?");
        if (strcmp(argv[3], "update-fallback")) {
          strcpy(status.update_path, "sdmc:/luma/payloads/firmftp.firm");
        }
      }
      // The page button needs an available check to open the dialog; the
      // previewed state follows once it is open.
      AppUiSnapshot opening = status;
      opening.update_check_available = true;
      app_ui_present(&opening);
      tap(195, 218);
      tap_button("Check for updates");
      app_ui_present(&status);
    }
    if (!strncmp(argv[3], "server-", 7)) {
      status.client_count = 2;
      status.clients[0] = (AppUiTransfer){
          .session_id = 1, .authenticated = true, .transferring = true};
      status.clients[1] =
          (AppUiTransfer){.session_id = 2, .authenticated = true, .slot = 1};
      strcpy(status.guidance, "Use any FTP client.\nFiles are protected.");
      status.writes_configured = true;
      system_status.storage_total_valid = system_status.storage_used_valid =
          true;
      system_status.storage_total_bytes = 32ull << 30;
      system_status.storage_used_bytes = 12ull << 30;
      system_status.wifi = APP_UI_WIFI_CONNECTED;
      system_status.signal_valid = true;
      system_status.signal_dbm = -52;
      app_ui_system_present(&system_status);
      if (!strcmp(argv[3], "server-offline")) {
        status.ready = false;
        strcpy(status.status, "Wi-Fi connection failed");
        strcpy(status.guidance,
               "Check Wi-Fi settings and signal.\nRetrying automatically.");
      }
      app_ui_present(&status);
      tap(195, 218);
      tap_button("Server details");
      if (!strcmp(argv[3], "server-network")) {
        tick(16);
      } else if (!strcmp(argv[3], "server-about")) {
        tick(16);
        tick(16);
      }
    }
    if (!strncmp(argv[3], "time", 4) && strncmp(argv[3], "timezone", 8)) {
      bool busy = !strcmp(argv[3], "time-busy");
      status.time_sources[0].available = status.time_sources[1].available =
          !strcmp(argv[3], "time");
      status.time_sync_busy = busy;
      status.time_source = 0;
      if (busy) {
        status.time_phase = APP_UI_TIME_BUSY;
        strcpy(status.time_sync_status, "Contacting time server...");
      } else if (!strcmp(argv[3], "time-synced")) {
        status.time_phase = APP_UI_TIME_SYNCED;
        strcpy(status.time_sync_status, "Clock synced");
      } else if (!strcmp(argv[3], "time-failed")) {
        status.time_phase = APP_UI_TIME_FAILED;
        status.time_source = 1;
        strcpy(status.time_sync_status, "Time sync timed out; try again");
      }
      app_ui_present(&status);
      tap(195, 218);
      tap_button("Sync time");
    }
    if (!strcmp(argv[3], "password-long")) {
      memset(status.username, 'u', sizeof(status.username) - 1);
      app_ui_present(&status);
      tap(80, 181);
      app_ui_password(
          "correct-horse-battery-staple-correct-horse-battery-staple-0123456");
    }
    if (!strncmp(argv[3], "log-theme-", 10)) {
      // A realistic mixed-level page, as the native logger hands it over:
      // no level tag, and every row of a wrapped entry carries its level.
      static const struct {
        LogLevel level;
        const char *text;
      } sample[APP_UI_LOG_ROWS] = {
          {LOG_INFO,
           "[000000.000] boot: firmftp firmftp-release-c962c2417742; cons"},
          {LOG_INFO, "ole 3DS XL"},
          {LOG_DEBUG,
           "[000000.049] logging: Display DEBUG; file DEBUG (enabled); sc"},
          {LOG_DEBUG, "rollback 196608 bytes"},
          {LOG_INFO,
           "[000005.692] network: Connecting using saved network slot 1 ("},
          {LOG_INFO, "DHCP)"},
          {LOG_DEBUG, "[000005.716] state: AP SELECT (result 0)"},
          {LOG_DEBUG, "[000005.989] state: WPA KEYS VERIFIED (result 0)"},
          {LOG_DEBUG, "[000013.001] state: DHCP BOUND (result 0)"},
          {LOG_INFO,
           "[000013.001] network: Connected; FTP service ready at 192.0.2"},
          {LOG_INFO, ".10:21"},
          {LOG_INFO, "[000043.028] time: Syncing clock using NTP Pool"},
          {LOG_INFO, "[000043.347] time: Clock synced to UTC"},
          {LOG_WARN,
           "[003491.243] power: Battery low. File changes are locked unti"},
          {LOG_WARN, "l charging; active operations may finish"},
          {LOG_DEBUG, "[003704.949] state: GROUP KEY UPDATE (result 0)"},
          {LOG_ERROR,
           "[004100.512] log file: sync failed (result 8); SD logging sto"},
          {LOG_ERROR, "pped, screen remains active"},
          {LOG_INFO,
           "[004120.002] FTP: Client 3 connected from 192.0.2.20; awaitin"},
      };
      LogLevel sample_levels[APP_UI_LOG_ROWS];
      for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
        snprintf(log_rows[row], sizeof(log_rows[row]), "%s", sample[row].text);
        sample_levels[row] = sample[row].level;
      }
      unsigned chosen = (unsigned)(argv[3][10] - '0');
      log_status =
          (LogDisplayStatus){LOG_DEBUG, LOG_DEBUG, LOG_DISPLAY_FILE_ENABLED};
      app_ui_log_theme(chosen);
      app_ui_log_present(
          &log_status, log_rows, sample_levels, APP_UI_LOG_ROWS, false);
      settings.values.log_theme = chosen < SETTINGS_LOG_THEMES ? chosen : 0;
      app_ui_settings_present(&settings);
      tap(270, 218);
      tap_button("Logs");
      tap_button("Appearance");
    }
    if (!strcmp(argv[3], "interrupt")) {
      tap(195, 218);
      app_ui_confirm_interruption();
    }
    if (!strcmp(argv[3], "recent")) {
      status.client_count = 0;
      status.recent_count = 3;
      status.recent[0] =
          (AppUiFileResult){.filename = "holiday-photo.jpg",
                            .uploading = true,
                            .failed = true,
                            .reason = "Write failed. Check free space"};
      status.recent[1] =
          (AppUiFileResult){.filename = "backup.zip", .bytes = 48u << 20};
      status.recent[2] =
          (AppUiFileResult){.filename = "notes.txt", .cancelled = true};
      app_ui_present(&status);
      tap(120, 218);
    }
    if (!strcmp(argv[3], "transfers") || !strcmp(argv[3], "disconnect")) {
      status.client_count = 3;
      status.clients[0] = (AppUiTransfer){.authenticated = true, .slot = 0};
      strcpy(status.clients[0].peer, "192.0.2.21");
      status.clients[1] = (AppUiTransfer){.authenticated = true,
                                          .transferring = true,
                                          .bytes = 24u * 1024u * 1024u,
                                          .slot = 1};
      status.clients[1].download_total = 48u << 20;
      status.clients[1].rate_valid = true;
      status.clients[1].bytes_per_second = 512u << 10;
      strcpy(status.clients[1].peer, "192.0.2.20");
      strcpy(status.clients[1].filename, "example-backup.zip");
      status.clients[2] = (AppUiTransfer){.authenticated = true,
                                          .transferring = true,
                                          .uploading = true,
                                          .bytes = 127u * 1024u,
                                          .slot = 2};
      status.clients[2].rate_valid = true;
      status.clients[2].bytes_per_second = 192u << 10;
      strcpy(status.clients[2].peer, "192.0.2.20");
      strcpy(status.clients[2].filename, "holiday-photo.jpg");
      for (unsigned i = 0; i < 3; ++i) {
        status.clients[i].session_id = i + 1;
      }
      app_ui_present(&status);
      tap(120, 218);
    }
    if (!strcmp(argv[3], "disconnect")) {
      tap(110, 80);
    }
    if (!strcmp(argv[3], "qr-escaped")) {
      strcpy(status.username, "test@user");
      app_ui_present(&status);
      app_ui_password("p%:/?# a");
      tap_button("QR with login");
    }
    if (!strcmp(argv[3], "qr") || !strcmp(argv[3], "qr-login")) {
      tap(80, 181);
      if (!strcmp(argv[3], "qr-login")) {
        app_ui_password("example-password");
        tap_button("QR with login");
      } else {
        tap_button("QR code");
      }
    }
    if (!strcmp(argv[3], "login") || !strcmp(argv[3], "password")) {
      tap(80, 181);
      if (!strcmp(argv[3], "password")) {
        app_ui_password("example-password");
      }
    }
    if (!strcmp(argv[3], "offline")) {
      status.ready = false;
      strcpy(status.status, "Searching for Wi-Fi...");
      app_ui_present(&status);
    }
    if (!strcmp(argv[3], "long")) {
      strcpy(status.address, "255.255.255.255");
      status.port = 65535;
      memset(status.hostname, 'h', sizeof(status.hostname) - 1);
      memset(status.network, 'n', sizeof(status.network) - 1);
      memset(status.username, 'u', sizeof(status.username) - 1);
      app_ui_present(&status);
    }
    tick(0);
  }
  if (argc == 1 || (argc > 3 && !strcmp(argv[3], "sd-removed"))) {
    system_status.wifi = APP_UI_WIFI_OFFLINE;
    system_status.storage_used_valid = system_status.storage_total_valid =
        false;
    app_ui_system_present(&system_status);
    app_ui_password("example-password");
    assert(!app_ui_screenshot(true));
    app_ui_sd_removed();
    tick(0);
    assert(has_label(lv_screen_active(), "SD card removed"));
    assert(!has_label(lv_screen_active(), "Save screenshot?"));
    assert(!app_ui_screenshot(true));
    for (unsigned button = 2; button <= 512; button *= 2) {
      tick(button);
      assert(app_ui_action() == APP_UI_NONE);
    }
    tap(80, 220);
    assert(app_ui_action() == APP_UI_NONE);
    app_ui_power_pressed(true);
    app_ui_screen_off();
    assert(has_label(lv_screen_active(), "SD card removed"));
    tick(1);
    assert(app_ui_action() == APP_UI_SHUTDOWN);
    tap(150, 198);
    assert(app_ui_action() == APP_UI_SHUTDOWN);
    tick(0);
  }
  if (argc > 1) {
    FILE *out = fopen(argv[1], "wb");
    assert(out);
    fprintf(out, "P6\n320 240\n255\n");
    for (unsigned y = 0; y < 240; y++) {
      for (unsigned x = 0; x < 320; x++) {
        unsigned pixel = frame[y][x];
        unsigned char rgb[] = {((pixel >> 11) & 31) * 255 / 31,
                               ((pixel >> 5) & 63) * 255 / 63,
                               (pixel & 31) * 255 / 31};
        assert(fwrite(rgb, 1, 3, out) == 3);
      }
    }
    assert(fclose(out) == 0);
  }
  if (argc > 2) {
    FILE *out = fopen(argv[2], "wb");
    assert(out);
    fprintf(out, "P6\n400 240\n255\n");
    for (unsigned y = 0; y < 240; ++y) {
      for (unsigned x = 0; x < 400; ++x) {
        unsigned pixel = top_frame[y][x];
        unsigned char rgb[] = {((pixel >> 11) & 31) * 255 / 31,
                               ((pixel >> 5) & 63) * 255 / 63,
                               (pixel & 31) * 255 / 31};
        assert(fwrite(rgb, 1, 3, out) == 3);
      }
    }
    assert(fclose(out) == 0);
  }
  if (argc > 4) {
    // Reproduce the column-major native framebuffers from the same pixels
    // exported above. The Python test independently decodes and compares.
    static uint16_t top[400][240], bottom[320][240];
    for (unsigned y = 0; y < 240; ++y) {
      for (unsigned x = 0; x < 400; ++x) {
        top[x][239 - y] = top_frame[y][x];
        if (x < 320) {
          bottom[x][239 - y] = frame[y][x];
        }
      }
    }
    size_t bytes;
    uint8_t *png = screenshot_encode(&top[0][0], &bottom[0][0], &bytes);
    assert(png && !((uintptr_t)png & 31) && bytes &&
           bytes <= SCREENSHOT_MAX_BYTES);
    FILE *out = fopen(argv[4], "wb");
    assert(out && fwrite(png, 1, bytes, out) == bytes && !fclose(out));
    free(png);
  }
  puts("UI smoke passed");
  return 0;
}
