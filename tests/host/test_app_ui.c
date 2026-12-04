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
  tap(160, 218);  // Empty transfer list fits its viewport.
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
  status.writes_allowed = false;
  app_ui_present(&status);
  /* Tab activation is immediate and each page remembers its action focus. */
  tap(265, 218);
  tap(240, 118);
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
  tap(240, 170);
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
  if (argc > 3) {
    if (!strcmp(argv[3], "charging")) {
      system_status.battery_valid = true;
      system_status.battery_percent = 75;
      system_status.charging = true;
      app_ui_system_present(&system_status);
    }
    if (!strcmp(argv[3], "server")) {
      tap(265, 218);
    }
    if (!strcmp(argv[3], "transfers")) {
      strcpy(status.activity,
             "Sending to 192.0.2.20\nexample-backup.zip\n24.0 MiB "
             "transferred\n\n192.0.2.21\nConnected");
      app_ui_present(&status);
      tap(160, 218);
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
