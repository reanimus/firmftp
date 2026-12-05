/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui.h"
#include "lvgl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../libraries/libn3ds/include/arm11/font_6x10.h"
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
static void tick(uint32_t keys) {
  clock_ms += 40;
  app_ui_poll(keys, keys, clock_ms);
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
  app_ui_touch(false, x, y);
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
static void keyboard_key(const char *caption) {
  lv_obj_t *title = find_label(lv_screen_active(), "New FTP password");
  if (!title) {
    title = find_label(lv_screen_active(), "FTP username");
  }
  static const char *const other_titles[] = {"Discovery name",
                                             "FTP port",
                                             "Size per log file",
                                             "Number of log files",
                                             "Maximum sessions",
                                             "Log history size",
                                             "Timezone offset",
                                             "First data port",
                                             "Last data port"};
  for (unsigned i = 0;
       !title && i < sizeof(other_titles) / sizeof(*other_titles);
       ++i) {
    title = find_label(lv_screen_active(), other_titles[i]);
  }
  assert(title);
  lv_obj_t *card = lv_obj_get_parent(title), *key = NULL;
  for (unsigned i = 0; i < lv_obj_get_child_count(card); ++i) {
    lv_obj_t *child = lv_obj_get_child(card, i);
    if (lv_obj_check_type(child, &lv_button_class) &&
        has_label(child, caption)) {
      key = child;
      break;
    }
  }
  assert(key);
  lv_obj_send_event(key, LV_EVENT_CLICKED, NULL);
  tick(0);
}
static void keyboard_tests(void) {
  tap_button("FTP");
  SettingsLogin edit = {0};
  tap_button("Login...");
  tap_button("Password...");
  assert(has_label(lv_screen_active(), "New FTP password"));
  keyboard_key("Done");  // Empty password cannot replace the current one.
  assert(app_ui_action() == APP_UI_NONE && !app_ui_take_login(&edit));
  tap(25, 120);  // Touch q.
  keyboard_key("Shift");
  keyboard_key("W");
  keyboard_key("Symbols");
  keyboard_key("=");
  keyboard_key("Space");
  keyboard_key("Back");
  assert(has_label(lv_screen_active(), "***"));
  assert(!has_label(lv_screen_active(), "qW="));
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && settings_login_valid(&edit));
  assert(edit.fields == SETTINGS_PASSWORD && !strcmp(edit.password, "qW="));
  assert(!app_ui_take_login(&edit));
  tap_button("Password...");
  assert(!has_label(lv_screen_active(), "***"));  // Never prefill passwords.
  keyboard_key("q");
  tick(2);  // B cancels without staging an edit.
  assert(app_ui_action() == APP_UI_NONE && !app_ui_take_login(&edit));
  tap_button("Password...");
  keyboard_key("q");
  keyboard_key("Clear");
  for (unsigned i = 0; i < 70; ++i) {
    keyboard_key("a");
  }
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && strlen(edit.password) == 64);
  tap_button("Username...");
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
  tap_button("Password...");
  tick(16);  // D-pad right then A enters the second key (2).
  tick(1);
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_LOGIN);
  assert(app_ui_take_login(&edit) && !strcmp(edit.password, "2"));
  tap_button("Password...");
  keyboard_key("q");
  keyboard_key("Cancel");
  assert(app_ui_action() == APP_UI_NONE && !app_ui_take_login(&edit));
  tap_button("Password...");
  keyboard_key("q");
  tick(8);  // START also discards private input.
  assert(!has_label(lv_screen_active(), "New FTP password"));
  assert(!app_ui_take_login(&edit));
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
  enter_number("1023");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);
  enter_number("65535");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.port == 65535);
  tap_button("Port: 2121");
  enter_number("2222");
  tick(2);
  assert(app_ui_action() == APP_UI_NONE && !app_ui_take_settings(&edited));
  tap_button("Data ports...");
  assert(!has_label(lv_screen_active(), "Port: 2121"));
  assert(!has_label(lv_screen_active(), "Sessions: 4"));
  tick(2);
  assert(has_label(lv_screen_active(), "Login..."));
  tap_button("Data ports...");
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
  tap_button("Screen");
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
  tap_button("Size: 1.0 MiB");
  keyboard_key("Bytes");
  enter_number("4095");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);
  enter_number("16777216");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) &&
         edited.log_file_max_bytes == 16777216);
  tap_button("Keep: 8 files");
  for (unsigned i = 0; i < 10; ++i) {
    tap_button("-");
  }
  assert(has_label(lv_screen_active(), "1 files"));
  tap_button("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.log_keep_files == 1);
  tap_button("History: 192 KiB");
  keyboard_key("Bytes");
  enter_number("1649");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);
  enter_number("8388608");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.scrollback_bytes == 8388608);
  tap_button("FTP");
  tap_button("Sessions: 4");
  enter_number("33");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_NONE);
  enter_number("32");
  keyboard_key("Done");
  assert(app_ui_action() == APP_UI_EDIT_SETTINGS);
  assert(app_ui_take_settings(&edited) && edited.max_sessions == 32);
  tap_button("Screen");
  tap_button("Timezone...");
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
  lv_obj_t *port = find_label(screen, "Port 0");
  assert(port && lv_obj_is_hidden(port));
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

static void scroll_boundaries(AppUiSnapshot *snapshot) {
  tap(50, 218);  // Connect.
  tap(80, 181);  // Username-only login details fit without scrolling.
  check_scroll_ends(false);
  tap(80, 207);
  app_ui_password("short-test-value");
  tick(0);
  check_scroll_ends(false);
  tap(80, 207);
  // Maximum configured credentials remain complete and scrollable. The label
  // borrows the private static buffer, which must be erased when closed.
  char saved_username[sizeof(snapshot->username)];
  memcpy(saved_username, snapshot->username, sizeof(saved_username));
  memset(snapshot->username, 'u', sizeof(snapshot->username) - 1);
  snapshot->username[sizeof(snapshot->username) - 1] = 0;
  char password[65];
  memset(password, 'p', sizeof(password) - 1);
  password[sizeof(password) - 1] = 0;
  app_ui_present(snapshot);
  app_ui_password(password);
  tick(0);
  char expected[128];
  snprintf(expected,
           sizeof(expected),
           "Username: %s\n\nPassword: %s",
           snapshot->username,
           password);
  lv_obj_t *credentials = find_label(lv_screen_active(), expected);
  assert(credentials);
  const char *private_text = lv_label_get_text(credentials);
  check_scroll_ends(true);
  tap(80, 207);
  for (size_t index = 0; index < strlen(expected); ++index) {
    assert(private_text[index] == 0);
  }
  memcpy(snapshot->username, saved_username, sizeof(saved_username));
  app_ui_present(snapshot);
  tap(120, 218);  // Empty transfer list fits its viewport.
  check_scroll_ends(false);
  strcpy(snapshot->activity,
         "Client 1\nFile 1\nSending\n\nClient 2\nFile 2\nReceiving\n\n"
         "Client 3\nFile 3\nSending\n\nClient 4\nFile 4\nReceiving");
  app_ui_present(snapshot);
  tick(0);
  check_scroll_ends(true);
  // A new, shorter snapshot must use its new bounds on the next key press.
  tick(128);
  snapshot->activity[0] = 0;
  app_ui_present(snapshot);
  tick(128);
  check_scroll_ends(false);
  tap(50, 218);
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
  assert(app_ui_log_init(flush_top, default_font));
  char log_rows[APP_UI_LOG_ROWS][LOG_COLUMNS + 1];
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    memset(log_rows[row], 'M', LOG_COLUMNS);
    log_rows[row][LOG_COLUMNS] = 0;
  }
  LogDisplayStatus log_status = {LOG_INFO, LOG_DEBUG, LOG_DISPLAY_FILE_ENABLED};
  app_ui_log_present(&log_status, log_rows, APP_UI_LOG_ROWS, false);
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
    app_ui_log_present(&log_status, log_rows, APP_UI_LOG_ROWS, false);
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
    app_ui_log_present(&log_status, log_rows, APP_UI_LOG_ROWS, false);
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
  assert(has_label(lv_screen_active(), "Username: Not configured"));
  tap(80, 207);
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
  strcpy(status.details, "Build: example\nStage: serving\nResult: 0");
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
  assert(has_label(lv_screen_active(), "Username: example"));
  lv_obj_t *login_body = find_label(lv_screen_active(), "Username: example");
  assert(!strstr(lv_label_get_text(login_body), "Address:"));
  assert(!strstr(lv_label_get_text(login_body), "Password:"));
  tick(16);
  tick(1);
  assert(app_ui_action() == APP_UI_REVEAL);
  app_ui_password("disposable-test-value");
  assert(has_label(lv_screen_active(), "Login details"));
  assert(has_label(lv_screen_active(),
                   "Username: example\n\nPassword: disposable-test-value"));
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
  app_ui_present(&status);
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
  /* Tab activation is immediate and each page remembers its action focus. */
  tap(195, 218);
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
  status.time_sync_available = true;
  strcpy(status.time_sync_status, "Clock synced");
  app_ui_present(&status);
  tap_button("Sync time");
  assert(app_ui_action() == APP_UI_SYNC_TIME);
  assert(has_label(lv_screen_active(), "Clock synced"));
  status.time_sync_available = false;
  app_ui_present(&status);
  tap_button("Sync time");
  assert(app_ui_action() == APP_UI_NONE);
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
  /* Background taps neither close a dialog nor activate the page beneath it. */
  tap(80, 181);
  tap(160, 100);
  tap(240, 207);
  assert(app_ui_action() == APP_UI_REVEAL);
  tap(80, 207);
  assert(app_ui_action() == APP_UI_NONE);
  // B closes a dialog, while shoulders close it (and hide passwords) before
  // switching tabs. Either shoulder also returns log focus to the dashboard.
  tap(80, 181);
  tick(2);
  assert(!has_label(lv_screen_active(), "Username: example"));
  tick(1);
  tick(16);
  tick(1);
  assert(app_ui_action() == APP_UI_REVEAL);
  app_ui_password("tab-change-secret");
  tick(256);
  assert(!has_label(lv_screen_active(),
                    "Username: example\n\nPassword: tab-change-secret"));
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
  tap(240, 207);
  assert(app_ui_action() == APP_UI_NONE);
  tap(80, 207);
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
  app_ui_log_present(&log_status, log_rows, APP_UI_LOG_ROWS, true);
  tick(0);
  assert(!memcmp(before, frame, sizeof(frame)));
  AppUiSettings settings = {
      .values = {.brightness = 0.4f,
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
                 .scrollback_bytes = 196608},
      .brightness = {16, 142, true},
      .available = true,
  };
  strcpy(settings.status, "Changes preview immediately.");
  app_ui_settings_present(&settings);
  tap(270, 218);
  assert(has_label(lv_screen_active(), "Brightness 40%"));
  assert(has_label(lv_screen_active(), "Display: Info"));
  tap_button("Save settings");
  assert(app_ui_action() == APP_UI_NONE);
  tap_button("Display: Info");
  assert(app_ui_action() == APP_UI_DISPLAY_LEVEL);
  tap_button("Logs");
  assert(has_label(lv_screen_active(), "Level: Debug"));
  tap_button("Level: Debug");
  assert(app_ui_action() == APP_UI_FILE_LEVEL);
  tap_button("File log: Off");
  assert(app_ui_action() == APP_UI_FILE_TOGGLE);
  settings.dirty = true;
  strcpy(settings.status, "Preview only. Save to keep.");
  app_ui_settings_present(&settings);
  tap_button("Save settings");
  assert(app_ui_action() == APP_UI_SAVE_SETTINGS);
  settings.saving = true;
  app_ui_settings_present(&settings);
  tap_button("File log: Off");
  tap_button("Saving...");
  assert(app_ui_action() == APP_UI_NONE);
  settings.saving = false;
  settings.values.brightness = 0.0f;
  app_ui_settings_present(&settings);
  tap_button("Screen");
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
  tick(128);  // Down reaches Display level.
  tick(1);
  assert(app_ui_action() == APP_UI_DISPLAY_LEVEL);
  settings.values.brightness = 0.4f;
  settings.saving = true;
  app_ui_settings_present(&settings);
  tap(slider_bounds.x2, (slider_bounds.y1 + slider_bounds.y2) / 2);
  tick(16);
  assert(app_ui_action() == APP_UI_NONE);
  assert(lv_slider_get_value(slider) == 40);
  settings.saving = false;
  app_ui_settings_present(&settings);
  keyboard_tests();
  extra_settings_tests();
  tap(50, 218);
  if (argc > 3) {
    if (!strcmp(argv[3], "keyboard")) {
      tap(270, 218);
      tap_button("FTP");
      tap_button("Login...");
      tap_button("Password...");
    }
    if (!strcmp(argv[3], "settings-size")) {
      tap(270, 218);
      tap_button("Logs");
      tap_button("Size: 1.0 MiB");
    }
    if (!strcmp(argv[3], "settings-count")) {
      tap(270, 218);
      tap_button("Logs");
      tap_button("Keep: 8 files");
    }
    if (!strcmp(argv[3], "settings-zone")) {
      tap(270, 218);
      tap_button("Screen");
      tap_button("Timezone...");
      tap_button("America/");
    }
    if (!strcmp(argv[3], "settings-login")) {
      tap(270, 218);
      tap_button("FTP");
      tap_button("Login...");
    }
    if (!strcmp(argv[3], "settings")) {
      tap(270, 218);
      tap_button("Screen");
    }
    if (!strcmp(argv[3], "settings-ftp")) {
      tap(270, 218);
      tap_button("FTP");
    }
    if (!strcmp(argv[3], "settings-ports")) {
      tap(270, 218);
      tap_button("FTP");
      tap_button("Data ports...");
    }
    if (!strcmp(argv[3], "settings-files")) {
      tap(270, 218);
      tap_button("Files");
    }
    if (!strcmp(argv[3], "settings-log")) {
      tap(270, 218);
      tap_button("Logs");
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
      status.time_sync_available = true;
      app_ui_present(&status);
      tap(195, 218);
    }
    if (!strcmp(argv[3], "update")) {
      status.update_install_available = true;
      strcpy(status.update_status,
             "Version 1.2.0 is available. Install this update?");
      strcpy(status.update_path, "sdmc:/luma/payloads/firmftp.firm");
      app_ui_present(&status);
      tap_button("Check for updates");
    }
    if (!strcmp(argv[3], "transfers")) {
      strcpy(status.activity,
             "Sending to 192.0.2.20\nexample-backup.zip\n24.0 MiB "
             "transferred\n\n192.0.2.21\nConnected");
      app_ui_present(&status);
      tap(120, 218);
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
  puts("UI smoke passed");
  return 0;
}
