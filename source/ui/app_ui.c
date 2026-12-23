/* SPDX-License-Identifier: GPL-3.0-only */
#include "runtime_stats.h"
#include "platform.h"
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
  ui_screenshot_cancel();
  ui_settings_close_choices();
  if (ui.dialog == DIALOG_SHUTDOWN) {
    ui_shutdown_close();
    return;
  }
  if (ui.dialog == DIALOG_FTP_RESTART) {
    ui.settings.confirm_ftp_restart = false;
    ui.action = APP_UI_CANCEL_FTP_SAVE;
  }
  if (ui.dialog == DIALOG_UPDATE) {
    ui.action = APP_UI_CANCEL_UPDATE;
  }
  if (ui.keyboard_field && ui.keyboard_password) {
    // Pinned LVGL returns its allocated password storage here. Erase the
    // current draft before widget destruction; prior reallocations are owned
    // by LVGL and do not provide a secure-erasure guarantee.
    const char *password = lv_textarea_get_text(ui.keyboard_field);
    settings_erase((void *)password, strlen(password));
  }
  ui.update_spinner = ui.update_bar = NULL;
  if (ui.overlay) {
    lv_obj_delete(ui.overlay);
  }
  ui_qr_release();
  ui.password_offset = 0;
  ui.qr_private = false;
  ui_zone_map_release();
  memset(ui.zone_map_controls, 0, sizeof(ui.zone_map_controls));
  ui.overlay = ui.dialog_body = ui.dialog_viewport = ui.zone_list = NULL;
  ui.dialog = DIALOG_NONE;
  ui.dialog_count = 0;
  ui.keyboard = ui.keyboard_field = ui.keyboard_hint = NULL;
  settings_erase(ui.keyboard_text, sizeof(ui.keyboard_text));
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
  ui_zone_refresh_focus();
  for (unsigned i = 0; i < ui.dialog_count; ++i) {
    if (i == ui.dialog_focus) {
      lv_obj_add_state(ui.dialog_buttons[i], LV_STATE_FOCUSED);
    } else {
      lv_obj_remove_state(ui.dialog_buttons[i], LV_STATE_FOCUSED);
    }
  }
}
static lv_obj_t *busy_spinner(lv_obj_t *parent, int x, int y) {
  lv_obj_t *spinner = lv_spinner_create(parent);
  lv_obj_set_pos(spinner, x, y);
  lv_obj_set_size(spinner, 16, 16);
  lv_spinner_set_anim_params(spinner, 1000, 90);
  lv_obj_set_style_arc_width(spinner, 3, LV_PART_MAIN);
  lv_obj_set_style_arc_width(spinner, 3, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(spinner, lv_color_hex(0xd5e5ee), LV_PART_MAIN);
  lv_obj_set_style_arc_color(
      spinner, lv_color_hex(0x159bd1), LV_PART_INDICATOR);
  return spinner;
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
                dialog == DIALOG_LOGIN                                   ? 64
                : (dialog == DIALOG_PASSWORD || dialog == DIALOG_UPDATE) ? 134
                                                                         : 288,
                32,
                CLOSE_DIALOG);
  ui.dialog_count = 1;
  if (dialog == DIALOG_LOGIN) {
    ui.dialog_buttons[1] =
        ui_button(card, "Show password", 78, 184, 132, 32, APP_UI_REVEAL);
    ui.dialog_buttons[2] =
        ui_button(card, "QR code", 216, 184, 80, 32, SHOW_QR);
    ui.dialog_count = 3;
  } else if (dialog == DIALOG_PASSWORD) {
    ui.dialog_buttons[1] =
        ui_button(card, "QR with login", 150, 184, 146, 32, SHOW_QR);
    ui.dialog_count = 2;
  }
  if (dialog == DIALOG_UPDATE) {
    lv_obj_set_scrollable(ui.dialog_viewport, false);
    lv_obj_set_width(ui.dialog_body, 280);
    lv_obj_set_style_text_line_space(ui.dialog_body, 2, 0);
    lv_label_set_text(hint, "B: Back");
    ui.update_spinner = busy_spinner(card, 12, 164);
    lv_obj_set_x(hint, 36);
    lv_obj_set_width(hint, 248);
    lv_obj_set_height(ui.dialog_viewport, 104);
    ui.update_bar = ui_progress_bar(card, 12, 153, 280, 6);
    ui.dialog_buttons[1] =
        ui_button(card, "Check again", 150, 184, 146, 32, UPDATE_ACTION);
    ui.dialog_count = 2;
  }
  present_dialog();
  ui_refresh_focus();
}
static void present_dialog(void) {
  if (ui.dialog == DIALOG_FTP_RESTART) {
    return;
  }
  if (ui.dialog == DIALOG_SHUTDOWN) {
    ui_shutdown_present();
    return;
  }
  if (ui.dialog == DIALOG_NONE || ui.dialog == DIALOG_DISCONNECT ||
      ui.dialog == DIALOG_QR || ui.dialog == DIALOG_PASSWORD ||
      ui.dialog == DIALOG_KEYBOARD || ui.dialog == DIALOG_ZONE) {
    return;
  }
  static FTP_WORK char details[1200];
  if (ui.dialog == DIALOG_UPDATE) {
    lv_obj_set_hidden(ui.update_spinner, !ui.snapshot.update_busy);
    lv_obj_set_hidden(ui.update_bar, !ui.snapshot.update_total_bytes);
    if (ui.snapshot.update_total_bytes) {
      uint64_t percent = (uint64_t)ui.snapshot.update_received_bytes * 100 /
                         ui.snapshot.update_total_bytes;
      lv_bar_set_value(
          ui.update_bar, percent > 100 ? 100 : (int32_t)percent, LV_ANIM_OFF);
    }
    snprintf(details,
             sizeof(details),
             "Running %s\n%s",
             FIRMFTP_VERSION,
             ui.snapshot.update_status);
    ui_button_text(
        ui.dialog_buttons[1],
        ui.snapshot.update_install_available
            ? (ui.snapshot.update_path[0] ? "Install update" : "Download")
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
    ui_enabled(ui.dialog_buttons[2], ui.snapshot.ready);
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
  if (ui.dialog == DIALOG_UPDATE) {
    // Long transport errors still fit the fixed card without hiding controls.
    lv_obj_set_style_text_font(ui.dialog_body, &lv_font_montserrat_14, 0);
    lv_obj_update_layout(ui.dialog_body);
    if (lv_obj_get_height(ui.dialog_body) > 104) {
      lv_obj_set_style_text_font(ui.dialog_body, &lv_font_montserrat_12, 0);
    }
  }
}
// LVGL callbacks stage values only; main applies hardware changes in its poll.
static void build_page(void) {
  ui_close_dialog();
  if (ui.settings_tabview) {
    lv_obj_delete(ui.settings_tabview);
    ui.settings_tabview = NULL;
  }
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    lv_obj_clean(ui.pages[page]);
  }
  ui.content = ui.pages[ui.page];
  lv_tabview_set_active(ui.tabview, ui.page, LV_ANIM_OFF);
  ui.button_count = 0;
  ui.brightness_slider = NULL;
  memset(ui.level_dropdowns, 0, sizeof(ui.level_dropdowns));
  ui.count_row = ui.count_spinbox = ui.count_less = ui.count_more = NULL;
  ui.caption = ui.address = ui.port = ui.hostname = ui.network = NULL;
  ui.status = ui.permissions = ui.viewport = ui.body = NULL;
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
    ui_transfers_build();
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
        ui_label(ui.content, 32, 160, 276, &lv_font_montserrat_10, "", false);
    ui.time_spinner = busy_spinner(ui.content, 12, 158);
    lv_obj_set_style_text_color(ui.buttons[2], lv_color_hex(0x9c4545), 0);
  }
  present_page();
  ui_refresh_focus();
}
void ui_clicked(lv_event_t *event) {
  lv_obj_t *target = lv_event_get_target_obj(event);
  if (ui.dialog == DIALOG_SD_REMOVED) {
    if (target == ui.dialog_buttons[0]) {
      ui.action = APP_UI_SHUTDOWN;
    }
    return;
  }
  if (ui_screenshot_click(target) ||
      lv_obj_has_state(target, LV_STATE_DISABLED) ||
      ui.action == APP_UI_SHUTDOWN ||
      ui.action == APP_UI_CONFIRM_INTERRUPTION) {
    return;
  }
  // A different action dismisses any uncommitted dropdown highlight.
  ui_settings_close_choices();
  unsigned action = (unsigned)(uintptr_t)lv_event_get_user_data(event);
  for (unsigned i = 0; i < ui.button_count; ++i) {
    if (target == ui.buttons[i]) {
      ui.focus[ui.page] = i;
    }
  }
  if (ui_shutdown_action(action)) {
    ui_refresh_focus();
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
        ui.page_rebuild_pending = true;
        return;
      }
      return;
    }
  }
  if (action == SHOW_QR) {
    ui_qr_show();
    return;
  }
  if (ui.dialog == DIALOG_DISCONNECT) {
    ui_close_dialog();
    if (action == APP_UI_DISCONNECT) {
      ui.action = APP_UI_DISCONNECT;
    }
    return;
  }
  if (ui.dialog == DIALOG_FTP_RESTART) {
    ui_close_dialog();
    if (action == APP_UI_CONFIRM_FTP_SAVE) {
      ui.action = APP_UI_CONFIRM_FTP_SAVE;
    }
    return;
  }
  if (action == APP_UI_UNLOCK && ui.snapshot.writes_allowed) {
    action = APP_UI_LOCK;
  }
  if (action >= SETTINGS_GENERAL && action <= SETTINGS_LOG) {
    ui.settings_page = action - SETTINGS_GENERAL;
    ui.ftp_subpage = 0;
    ui.page_rebuild_pending = true;
    return;
  } else if (action == SETTINGS_PORTS) {
    ui.ftp_subpage = 1;
    ui.page_rebuild_pending = true;
    return;
  } else if (action == SETTINGS_LOGIN) {
    ui.ftp_subpage = 2;
    ui.page_rebuild_pending = true;
    return;
  } else if (action == SETTINGS_PERFORMANCE &&
             ui.settings.performance_control) {
    ui.settings_edit = ui.settings.values;
    ui.settings_edit.new3ds_boost = !ui.settings.values.new3ds_boost;
    ui.settings_edit_ready = true;
    ui.action = APP_UI_EDIT_SETTINGS;
  } else if (action == SETTINGS_BATTERY_LOCK ||
             action == SETTINGS_BATTERY_DRAIN) {
    ui.settings_edit = ui.settings.values;
    if (action == SETTINGS_BATTERY_LOCK) {
      ui.settings_edit.low_battery_lock = !ui.settings.values.low_battery_lock;
    } else {
      ui.settings_edit.critical_battery_drain =
          !ui.settings.values.critical_battery_drain;
    }
    ui.settings_edit_ready = true;
    ui.action = APP_UI_EDIT_SETTINGS;
  } else if (action == SETTINGS_SCREEN_TIMEOUT) {
    ui.settings_edit = ui.settings.values;
    ui.settings_edit.screen_timeout_seconds =
        settings_timeout_next(ui.settings.values.screen_timeout_seconds);
    ui.settings_edit_ready = true;
    ui.action = APP_UI_EDIT_SETTINGS;
  } else if (action == EDIT_TIMEZONE) {
    ui_zone_map_start();
  } else if (ui_zone_activate(action)) {
    // The timezone view staged a selection or navigated within its dialog.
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
              ui.snapshot.low_battery ? "Low battery"
              : ui.logs               ? "Log controls"
              : ui.snapshot.ready     ? "Online"
                                      : "Offline");
  lv_obj_set_style_text_color(ui.badge,
                              lv_color_hex(ui.snapshot.low_battery ? 0xb3261e
                                           : ui.logs               ? 0x087bb4
                                           : ui.snapshot.ready     ? 0x267353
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
                   ui.snapshot.battery_locked      ? "Charge to unlock"
                   : ui.snapshot.always_writable   ? "Writes allowed"
                   : ui.snapshot.writes_allowed    ? "Protect files"
                   : ui.snapshot.writes_configured ? "Allow changes"
                                                   : "Read only");
    ui_enabled(ui.buttons[1],
               ui.snapshot.ready && ui.snapshot.writes_configured &&
                   !ui.snapshot.always_writable && !ui.snapshot.battery_locked);
  } else if (ui.page == PAGE_TRANSFERS) {
    ui_transfers_refresh();
  } else if (ui.page == PAGE_SETTINGS) {
    ui_settings_refresh();
  } else {
    ui_enabled(ui.buttons[3], ui.snapshot.time_sync_available);
    ui_enabled(ui.buttons[4],
               ui.snapshot.update_check_available ||
                   ui.snapshot.update_install_available);
    lv_obj_set_hidden(ui.time_spinner, !ui.snapshot.time_sync_busy);
    ui_set_text(ui.time_sync_status,
                ui.snapshot.time_sync_status[0] ? ui.snapshot.time_sync_status
                                                : "Sync UTC clock using NIST");
    ui_set_text(ui.status, ui.snapshot.status);
    ui_set_text(
        ui.permissions,
        ui.snapshot.battery_locked ? "Battery low: files locked until charging"
        : ui.snapshot.writes_allowed    ? "File changes are allowed"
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
  if (!input) {
    lv_display_delete(display);
    free(buffer);
    return false;
  }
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
  ui.tabview = ui_tabview_create(ui.screen, true);
  const char *tabs[] = {"Connect", "Transfers", "Server", "Settings"};
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    ui.pages[page] = ui_tabview_add(ui.tabview, tabs[page], page, true);
    ui.tabs[page] = lv_tabview_get_tab_button(ui.tabview, page);
    lv_obj_add_event_cb(ui.tabs[page], ui_clicked, LV_EVENT_CLICKED, NULL);
  }
  ui.initialized = true;
  strcpy(ui.snapshot.status, "Starting...");
  strcpy(ui.snapshot.guidance, "Preparing Wi-Fi and the SD card.");
  build_page();
  return true;
}
void app_ui_present(const AppUiSnapshot *snapshot) {
  if (!ui.initialized || !snapshot || ui.dialog == DIALOG_SD_REMOVED) {
    return;
  }
  if ((ui.dialog == DIALOG_PASSWORD || ui.dialog == DIALOG_QR) &&
      (!snapshot->ready || snapshot->port != ui.snapshot.port ||
       strcmp(snapshot->address, ui.snapshot.address) ||
       strcmp(snapshot->username, ui.snapshot.username))) {
    ui_close_dialog();
  }
  if (snapshot != &ui.snapshot) {
    ui.snapshot = *snapshot;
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

static void controller_input(uint32_t held,
                             uint32_t down,
                             uint32_t milliseconds) {
  bool editing = ui.dialog == DIALOG_KEYBOARD;
  bool back = !editing && (down & KEY_BACK) != 0;
  if (back && ui_settings_controls_poll(KEY_BACK, 0)) {
    return;
  }
  if (back && ui.dialog == DIALOG_ZONE) {
    ui_zone_back();
    back = false;
  }
  if (back && ui.dialog == DIALOG_NONE && ui.page == PAGE_SETTINGS &&
      ui.ftp_subpage) {
    ui.ftp_subpage = 0;
    build_page();
  }
  if (back) {
    ui_close_dialog();
    settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
  }
  if ((down & KEY_FOCUS) && !editing && ui.dialog != DIALOG_SHUTDOWN) {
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
      ui.dialog != DIALOG_SHUTDOWN && ui.dialog != DIALOG_FTP_RESTART &&
      (shoulders == KEY_PREVIOUS_TAB || shoulders == KEY_NEXT_TAB) &&
      (down & shoulders);
  if (change_tab) {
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
      ui_keyboard_poll(down, direction);
    } else if (ui.dialog == DIALOG_ZONE) {
      ui_zone_poll(down, direction);
    } else if (ui.dialog == DIALOG_DISCONNECT || ui.dialog == DIALOG_QR ||
               ui.dialog == DIALOG_SHUTDOWN ||
               ui.dialog == DIALOG_FTP_RESTART) {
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
    } else if (ui_settings_controls_poll(down, direction)) {
      // An open choice list consumes navigation until A or B closes it.
    } else if (ui.page == PAGE_TRANSFERS) {
      ui_transfers_input(down);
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
}
void app_ui_poll(uint32_t held, uint32_t down, uint32_t milliseconds) {
  if (!ui.initialized) {
    return;
  }
  ui.now = milliseconds;
  if (ui.dialog == DIALOG_SD_REMOVED) {
    if (down & KEY_CONFIRM) {
      ui.action = APP_UI_SHUTDOWN;
    }
  } else if (!ui_screenshot_input(down)) {
    controller_input(held, down, milliseconds);
  }
  if ((ui.dialog == DIALOG_PASSWORD || ui.qr_private) &&
      (uint32_t)(milliseconds - ui.revealed) >= 30000) {
    ui_close_dialog();
  }
  if ((uint32_t)(milliseconds - ui.rendered) >= 33) {
    ui.rendered = milliseconds;
#ifdef FIRMFTP_RUNTIME_STATS
    uint32_t start = platform_ticks();
#endif
    lv_timer_handler();
#ifdef FIRMFTP_RUNTIME_STATS
    runtime_render(platform_ticks() - start);
#endif
  }
  // Input callbacks run inside LVGL's timer/event/layout stack. Constructing a
  // nested tabview there adds layout recursion to the application stack.
  // Rebuild only after LVGL and controller callbacks unwind; never delete the
  // tab button while its event is still being dispatched.
  if (ui.page_rebuild_pending) {
    ui.page_rebuild_pending = false;
    build_page();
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
  size_t length = strlen(password);
  ui.password_offset = strlen(ui.secret) - (length > 64 ? 64 : length);
  ui.revealed = ui.now;
  lv_obj_set_style_text_font(ui.dialog_body, &lv_font_montserrat_16, 0);
  lv_label_set_text_static(ui.dialog_body, ui.secret);
}
void app_ui_screen_off(void) {
  if (!ui.initialized) {
    return;
  }
  // A lid closure during a tap must not turn into a click on release.
  ui_screenshot_cancel();
  ui.touching = false;
  lv_indev_reset(NULL, NULL);
  if (ui.dialog == DIALOG_PASSWORD || ui.dialog == DIALOG_QR) {
    ui_close_dialog();
  }
}

void app_ui_touch(bool pressed, unsigned x, unsigned y) {
  ui.touching = pressed;
  // Native release/timeout samples have no coordinates. LVGL resolves some
  // controls (notably dropdown options) at release, so retain the last contact.
  if (pressed) {
    ui.touch_x = x > 319 ? 319 : x;
    ui.touch_y = y > 239 ? 239 : y;
  }
  if (pressed && ui.initialized && ui.logs) {
    ui.logs = false;
    app_ui_log_focus(false);
    present_page();
    ui_refresh_focus();
  }
}

void app_ui_settings_present(const AppUiSettings *settings) {
  if (!ui.initialized || !settings || ui.dialog == DIALOG_SD_REMOVED) {
    return;
  }
  if (ui.page == PAGE_SETTINGS && ui.settings_page == 0 &&
      ui.settings.performance_control != settings->performance_control) {
    ui.page_rebuild_pending = true;
  }
  ui.settings = *settings;
  ui_ftp_restart_present();
  ui_shutdown_present();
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
