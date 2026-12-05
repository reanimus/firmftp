/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include "ftp_memory.h"
#include "release_version.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

FTP_WORK UiContext ui;

static void present_page(void);
static void present_dialog(void);
static void build_page(void);

static void erase_secret(void) {
  volatile char *byte = ui.secret;
  for (size_t i = 0; i < sizeof(ui.secret); ++i) {
    byte[i] = 0;
  }
}
void ui_close_dialog(void) {
  if (ui.dialog == DIALOG_UPDATE) {
    ui.action = APP_UI_CANCEL_UPDATE;
  }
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
  ui_refresh_focus();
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
void ui_refresh_focus(void) {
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
  ui_zone_refresh_focus();
  for (unsigned i = 0; i < ui.dialog_count; ++i) {
    if (i == ui.dialog_focus) {
      lv_obj_add_state(ui.dialog_buttons[i], LV_STATE_FOCUSED);
    } else {
      lv_obj_remove_state(ui.dialog_buttons[i], LV_STATE_FOCUSED);
    }
  }
}
static void open_dialog(UiDialog dialog) {
  ui_close_dialog();
  ui.dialog = dialog;
  ui.dialog_focus = 0;
  /* A full-screen input shield keeps taps from reaching the page below. */
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_color(ui.overlay, lv_color_hex(0x254457), 0);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_40, 0);
  lv_obj_t *card = ui_area(ui.overlay, 8, 8, 304, 224, true);
  const char *title = dialog == DIALOG_UPDATE   ? "Software update"
                      : dialog == DIALOG_SERVER ? "Server details"
                                                : "Login details";
  ui_label(card, 12, 10, 280, &lv_font_montserrat_20, title, false);
  ui.dialog_viewport = ui_area(card, 12, 44, 280, 116, false);
  lv_obj_set_scrollable(ui.dialog_viewport, true);
  lv_obj_set_scroll_dir(ui.dialog_viewport, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(ui.dialog_viewport, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_width(ui.dialog_viewport, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(ui.dialog_viewport, LV_OPA_60, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(
      ui.dialog_viewport, lv_color_hex(0x6d9bb4), LV_PART_SCROLLBAR);
  lv_obj_t *hint =
      ui_label(card,
               12,
               164,
               280,
               &lv_font_montserrat_14,
               dialog == DIALOG_PASSWORD ? "Hidden after 30 seconds"
                                         : "Up/Down: Scroll / B: Back",
               false);
  lv_obj_set_style_text_color(hint, lv_color_hex(0x597383), 0);
  ui.dialog_body =
      ui_label(ui.dialog_viewport, 0, 0, 268, &lv_font_montserrat_14, "", true);
  lv_obj_set_style_text_line_space(ui.dialog_body, 4, 0);
  ui.dialog_buttons[0] =
      ui_button(card,
                "Close",
                8,
                184,
                (dialog == DIALOG_LOGIN || dialog == DIALOG_UPDATE) ? 134 : 288,
                32,
                CLOSE_DIALOG);
  ui.dialog_count = 1;
  if (dialog == DIALOG_LOGIN) {
    ui.dialog_buttons[1] =
        ui_button(card, "Show password", 150, 184, 146, 32, APP_UI_REVEAL);
    ui.dialog_count = 2;
  }
  if (dialog == DIALOG_UPDATE) {
    ui.dialog_buttons[1] =
        ui_button(card, "Check again", 150, 184, 146, 32, UPDATE_ACTION);
    ui.dialog_count = 2;
  }
  present_dialog();
  ui_refresh_focus();
}
static void present_dialog(void) {
  if (ui.dialog == DIALOG_NONE || ui.dialog == DIALOG_PASSWORD ||
      ui.dialog == DIALOG_KEYBOARD || ui.dialog == DIALOG_COUNT ||
      ui.dialog == DIALOG_ZONE) {
    return;
  }
  static FTP_WORK char details[1200];
  if (ui.dialog == DIALOG_UPDATE) {
    snprintf(details,
             sizeof(details),
             "Running %s\n\n%s\n\n%s%s",
             FIRMFTP_VERSION,
             ui.snapshot.update_status,
             ui.snapshot.update_path[0] ? "Replace: " : "",
             ui.snapshot.update_path);
    ui_button_text(ui.dialog_buttons[1],
                   ui.snapshot.update_install_available ? "Install update"
                                                        : "Check again");
    ui_enabled(ui.dialog_buttons[1],
               ui.snapshot.update_install_available ||
                   ui.snapshot.update_check_available);
  } else if (ui.dialog == DIALOG_LOGIN) {
    snprintf(details,
             sizeof(details),
             "Username: %s",
             ui.snapshot.username[0] ? ui.snapshot.username : "Not configured");
    ui_enabled(ui.dialog_buttons[1], ui.snapshot.ready);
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
  ui_set_text(ui.dialog_body, details);
}
// LVGL callbacks stage values only; main applies hardware changes in its poll.
static void build_page(void) {
  ui_close_dialog();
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
    lv_obj_t *card = ui_area(ui.content, 8, 4, 304, 126, true);
    ui.caption = ui_label(
        card, 12, 8, 280, &lv_font_montserrat_14, "Connect using FTP", false);
    lv_obj_set_style_text_color(ui.caption, lv_color_hex(0x597383), 0);
    ui.address = ui_label(card, 12, 29, 188, &lv_font_montserrat_20, "", false);
    ui.port = ui_label(card, 202, 35, 90, &lv_font_montserrat_14, "", false);
    ui.hostname =
        ui_label(card, 12, 57, 280, &lv_font_montserrat_14, "", false);
    ui.network = ui_label(card, 12, 78, 280, &lv_font_montserrat_14, "", false);
    ui_page_button("Login details", 8, 136, OPEN_LOGIN);
    ui_page_button("Allow changes", 164, 136, APP_UI_UNLOCK);
  } else if (ui.page == PAGE_TRANSFERS) {
    lv_obj_t *card = ui_area(ui.content, 8, 4, 304, 162, true);
    ui_label(
        card, 12, 10, 280, &lv_font_montserrat_16, "File transfers", false);
    ui.viewport = ui_area(card, 12, 36, 280, 114, false);
    lv_obj_set_scrollable(ui.viewport, true);
    lv_obj_set_scroll_dir(ui.viewport, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(ui.viewport, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(ui.viewport, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(ui.viewport, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(
        ui.viewport, lv_color_hex(0x6d9bb4), LV_PART_SCROLLBAR);
    ui.body =
        ui_label(ui.viewport, 0, 0, 268, &lv_font_montserrat_14, "", true);
    lv_obj_set_style_text_line_space(ui.body, 4, 0);
  } else if (ui.page == PAGE_SETTINGS) {
    ui_settings_build();
  } else {
    lv_obj_t *card = ui_area(ui.content, 8, 4, 304, 40, true);
    ui.status = ui_label(card, 12, 4, 280, &lv_font_montserrat_14, "", false);
    ui.permissions =
        ui_label(card, 12, 22, 280, &lv_font_montserrat_10, "", false);
    ui_page_button("Server details", 8, 48, OPEN_SERVER);
    ui_page_button("Diagnostics", 164, 48, APP_UI_DIAGNOSTICS);
    ui_page_button("Power off", 164, 126, APP_UI_SHUTDOWN);
    ui_page_button("Sync time", 8, 87, APP_UI_SYNC_TIME);
    ui_page_button("Check for updates", 164, 87, OPEN_UPDATE);
    ui_label(ui.content,
             12,
             134,
             144,
             &lv_font_montserrat_14,
             "Version " FIRMFTP_VERSION,
             false);
    ui.time_sync_status =
        ui_label(ui.content, 12, 160, 296, &lv_font_montserrat_10, "", false);
    lv_obj_set_style_text_color(ui.buttons[2], lv_color_hex(0x9c4545), 0);
  }
  present_page();
  ui_refresh_focus();
}
void ui_clicked(lv_event_t *event) {
  lv_obj_t *target = lv_event_get_target_obj(event);
  if (lv_obj_has_state(target, LV_STATE_DISABLED)) {
    return;
  }
  unsigned action = (unsigned)(uintptr_t)lv_event_get_user_data(event);
  if (action >= KEYBOARD_ACTION &&
      action < KEYBOARD_ACTION + ui.keyboard_count) {
    ui_keyboard_input(action - KEYBOARD_ACTION);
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
    ui_zone_open(NULL);
  } else if (ui_zone_activate(action)) {
    // The timezone view staged a selection or navigated within its dialog.
  } else if (action == EDIT_LOG_COUNT) {
    ui_count_open();
  } else if (action == COUNT_LESS || action == COUNT_MORE) {
    if (action == COUNT_LESS && ui.log_count > 1) {
      --ui.log_count;
    }
    if (action == COUNT_MORE && ui.log_count < LOG_FILE_MAX_COUNT) {
      ++ui.log_count;
    }
    char count[32];
    snprintf(count, sizeof(count), "%u files", ui.log_count);
    ui_set_text(ui.dialog_body, count);
    ui_enabled(ui.dialog_buttons[0], ui.log_count > 1);
    ui_enabled(ui.dialog_buttons[1], ui.log_count < LOG_FILE_MAX_COUNT);
  } else if (action == COUNT_DONE) {
    ui.settings_edit = ui.settings.values;
    ui.settings_edit.log_keep_files = ui.log_count;
    ui.settings_edit_ready = true;
    ui.action = APP_UI_EDIT_SETTINGS;
    ui_close_dialog();
  } else if (action >= EDIT_USERNAME && action <= EDIT_PASSIVE_LAST) {
    ui_keyboard_open(action);
  } else if (action == OPEN_UPDATE) {
    open_dialog(DIALOG_UPDATE);
    ui.action = APP_UI_CHECK_UPDATE;
  } else if (action == UPDATE_ACTION) {
    ui.action = ui.snapshot.update_install_available ? APP_UI_INSTALL_UPDATE
                                                     : APP_UI_CHECK_UPDATE;
  } else if (action == OPEN_LOGIN) {
    open_dialog(DIALOG_LOGIN);
  } else if (action == OPEN_SERVER) {
    open_dialog(DIALOG_SERVER);
  } else if (action == CLOSE_DIALOG) {
    ui_close_dialog();
  } else {
    // A later event cannot replace a queued shutdown with an unlock.
    if (ui.action != APP_UI_SHUTDOWN) {
      ui.action = (AppUiAction)action;
    }
  }
  ui_refresh_focus();
}
static void present_page(void) {
  char text[192];
  ui_set_text(ui.badge,
              ui.logs             ? "Log controls"
              : ui.snapshot.ready ? "Online"
                                  : "Offline");
  lv_obj_set_style_text_color(ui.badge,
                              lv_color_hex(ui.logs             ? 0x087bb4
                                           : ui.snapshot.ready ? 0x267353
                                                               : 0x597383),
                              0);
  if (ui.page == PAGE_CONNECT) {
    ui_set_text(ui.caption,
                ui.snapshot.ready ? "Connect using FTP" : "Connection status");
    lv_obj_set_width(ui.address, ui.snapshot.ready ? 188 : 280);
    lv_obj_set_style_text_font(
        ui.address,
        ui.snapshot.ready ? &lv_font_montserrat_20 : &lv_font_montserrat_16,
        0);
    ui_set_text(ui.address,
                ui.snapshot.ready ? ui.snapshot.address : ui.snapshot.status);
    lv_obj_set_hidden(ui.port, !ui.snapshot.ready);
    lv_obj_set_height(ui.hostname, ui.snapshot.ready ? 18 : 38);
    lv_label_set_long_mode(
        ui.hostname,
        ui.snapshot.ready ? LV_LABEL_LONG_MODE_DOTS : LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_y(ui.network, ui.snapshot.ready ? 78 : 100);
    snprintf(text, sizeof(text), "Port %u", ui.snapshot.port);
    ui_set_text(ui.port, text);
    ui_set_text(
        ui.hostname,
        ui.snapshot.ready ? ui.snapshot.hostname : ui.snapshot.guidance);
    snprintf(text,
             sizeof(text),
             "Wi-Fi  %s",
             ui.snapshot.network[0] ? ui.snapshot.network : "Not selected");
    ui_set_text(ui.network, text);
    ui_button_text(ui.buttons[1],
                   ui.snapshot.always_writable     ? "Writes allowed"
                   : ui.snapshot.writes_allowed    ? "Protect files"
                   : ui.snapshot.writes_configured ? "Allow changes"
                                                   : "Read only");
    ui_enabled(ui.buttons[1],
               ui.snapshot.ready && ui.snapshot.writes_configured &&
                   !ui.snapshot.always_writable);
  } else if (ui.page == PAGE_TRANSFERS) {
    const char *activity = ui.snapshot.activity;
    ui_set_text(
        ui.body,
        !activity[0] || !strcmp(activity, "Waiting for a client")
            ? (ui.snapshot.ready ? "Connect an FTP client to this "
                                   "device.\n\nTransfers will appear here."
                                 : "The server is offline.\n\nReturn to "
                                   "Connect for status and next steps.")
            : activity);
  } else if (ui.page == PAGE_SETTINGS) {
    ui_settings_refresh();
  } else {
    ui_enabled(ui.buttons[3], ui.snapshot.time_sync_available);
    ui_enabled(ui.buttons[4],
               ui.snapshot.update_check_available ||
                   ui.snapshot.update_install_available);
    ui_set_text(ui.time_sync_status,
                ui.snapshot.time_sync_status[0] ? ui.snapshot.time_sync_status
                                                : "Sync UTC clock using NIST");
    ui_set_text(ui.status, ui.snapshot.status);
    ui_set_text(ui.permissions,
                ui.snapshot.writes_allowed ? "File changes are allowed"
                : ui.snapshot.writes_configured
                    ? "Files protected until unlocked"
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
  ui_label(ui.screen, 12, 5, 160, &lv_font_montserrat_16, "firmftp", false);
  ui.badge =
      ui_label(ui.screen, 190, 6, 118, &lv_font_montserrat_14, "", false);
  lv_obj_set_style_text_align(ui.badge, LV_TEXT_ALIGN_RIGHT, 0);
  ui.content = ui_area(ui.screen, 0, 28, 320, 174, false);
  // Navigation is one inset pill track, distinct from raised action buttons.
  lv_obj_t *tab_bar = ui_area(ui.screen, 8, 202, 304, 34, false);
  lv_obj_set_style_radius(tab_bar, 17, 0);
  lv_obj_set_style_bg_color(tab_bar, lv_color_hex(0xdce7ee), 0);
  lv_obj_set_style_bg_opa(tab_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(tab_bar, 1, 0);
  lv_obj_set_style_border_color(tab_bar, lv_color_hex(0xc4d5e0), 0);
  const char *tabs[] = {"Connect", "Transfers", "Server", "Settings"};
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    ui.tabs[page] =
        ui_button(tab_bar, tabs[page], 2 + page * 75, 2, 74, 28, APP_UI_NONE);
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
    ui_close_dialog();
  }
  present_page();
  present_dialog();
  ui_refresh_focus();
}
// Select a visible, ui_enabled control in the requested direction. Prefer the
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
      // controls rather than skipping it for a ui_button with a closer center.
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
    ui_zone_back();
    back = false;
  }
  if (back && ui.dialog == DIALOG_NONE && ui.page == PAGE_SETTINGS &&
      ui.ftp_subpage) {
    ui.ftp_subpage = 0;
    build_page();
  }
  if ((held & KEY_SHUTDOWN) || back) {
    ui_close_dialog();
    settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
  }
  if (down & KEY_FOCUS) {
    ui_close_dialog();
    settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
    ui.logs = !ui.logs;
    app_ui_log_focus(ui.logs);
    present_page();
    ui_refresh_focus();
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
    ui_close_dialog();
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
      ui_refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(
            ui.keyboard_buttons[ui.keyboard_focus], LV_EVENT_CLICKED, NULL);
      }
    } else if (ui.dialog == DIALOG_ZONE) {
      ui_zone_poll(down, direction);
    } else if (ui.dialog == DIALOG_COUNT) {
      if (down & directions) {
        ui.dialog_focus = directional_focus(
            ui.dialog_buttons, ui.dialog_count, ui.dialog_focus, direction);
      }
      ui_refresh_focus();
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
      ui_refresh_focus();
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
      ui_refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(
            ui.buttons[ui.focus[ui.page]], LV_EVENT_CLICKED, NULL);
      }
    }
  }
  if (ui.dialog == DIALOG_PASSWORD &&
      (uint32_t)(milliseconds - ui.revealed) >= 30000) {
    ui_close_dialog();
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
    ui_refresh_focus();
  }
}

void app_ui_settings_present(const AppUiSettings *settings) {
  if (!ui.initialized || !settings) {
    return;
  }
  ui.settings = *settings;
  if (ui.page == PAGE_SETTINGS) {
    present_page();
    ui_refresh_focus();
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
