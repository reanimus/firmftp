/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include <string.h>
#include <stdio.h>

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
  ui_refresh_focus();
  if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
    return;
  }
  ui.settings_edit = ui.settings.values;
  ui.settings_edit.brightness =
      lv_slider_get_value(lv_event_get_target_obj(event)) / 100.0f;
  ui.settings_edit_ready = true;
  ui.action = APP_UI_EDIT_SETTINGS;
}
void ui_settings_build(void) {
  static const char *const sections[] = {"General", "FTP", "Files", "Logs"};
  // Keep the section tabview beside the main tabview, not nested inside its
  // page. LVGL redraw recurses through every container; nesting both views
  // once exhausted the application stack before drawing the deepest controls.
  lv_obj_t *view = ui_tabview_create(ui.screen, false);
  ui.settings_tabview = view;
  lv_obj_set_y(view, 28);
  lv_obj_t *selected_page = NULL;
  for (unsigned i = 0; i < 4; ++i) {
    lv_obj_t *page = ui_tabview_add(view, sections[i], i, false);
    if (i == ui.settings_page) {
      selected_page = page;
    }
    lv_obj_t *section = lv_tabview_get_tab_button(view, i);
    ui.buttons[ui.button_count++] = section;
    lv_obj_add_event_cb(section,
                        ui_clicked,
                        LV_EVENT_CLICKED,
                        (void *)(uintptr_t)(SETTINGS_GENERAL + i));
  }
  lv_tabview_set_active(view, ui.settings_page, LV_ANIM_OFF);
  ui.content = selected_page;
  if (ui.settings_page == 0) {
    const bool performance = ui.settings.performance_control;
    lv_obj_t *card = ui_area(
        ui.content, 8, performance ? 30 : 34, 304, performance ? 40 : 48, true);
    ui.caption = ui_label(
        card, 12, performance ? 4 : 8, 280, &lv_font_montserrat_12, "", false);
    ui.brightness_slider = lv_slider_create(card);
    lv_obj_set_pos(ui.brightness_slider, 16, performance ? 28 : 34);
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
    lv_obj_add_event_cb(
        ui.brightness_slider, brightness_changed, LV_EVENT_VALUE_CHANGED, NULL);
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
    int row = performance ? 73 : 86;
    ui_setting_button("Timezone", 8, row, EDIT_TIMEZONE);
    ui_setting_button("", 164, row, SETTINGS_SCREEN_TIMEOUT);
    if (performance) {
      ui_setting_button("", 8, 114, SETTINGS_PERFORMANCE);
      lv_obj_set_width(ui.buttons[7], 304);
      for (unsigned i = 5; i <= 7; ++i) {
        lv_obj_set_height(ui.buttons[i], 27);
      }
    }
    ui.body =
        ui_label(ui.content,
                 12,
                 performance ? 101 : 118,
                 296,
                 performance ? &lv_font_montserrat_10 : &lv_font_montserrat_12,
                 "",
                 false);
    lv_label_set_long_mode(ui.body, LV_LABEL_LONG_DOT);
  } else if (ui.settings_page == 1 && ui.ftp_subpage == 1) {
    ui_setting_button("", 8, 34, EDIT_PASSIVE_FIRST);
    ui_setting_button("", 164, 34, EDIT_PASSIVE_LAST);
    ui_label(ui.content,
             12,
             103,
             296,
             &lv_font_montserrat_10,
             "Save checks range and sessions.\nB: Back to FTP settings.",
             true);
  } else if (ui.settings_page == 1 && ui.ftp_subpage == 2) {
    ui.caption =
        ui_label(ui.content, 12, 36, 296, &lv_font_montserrat_14, "", false);
    ui_setting_button("Username", 8, 66, EDIT_USERNAME);
    ui_setting_button("Password", 164, 66, EDIT_PASSWORD);
    ui_label(ui.content,
             12,
             103,
             296,
             &lv_font_montserrat_10,
             "Password is never displayed here.\nB: Back to FTP settings.",
             true);
  } else if (ui.settings_page == 1) {
    ui_setting_button("Login", 8, 34, SETTINGS_LOGIN);
    ui_setting_button("", 164, 34, EDIT_HOSTNAME);
    ui_setting_button("", 8, 66, EDIT_PORT);
    ui_count_create(164, 66, true);
    ui_setting_button("Data ports", 8, 98, SETTINGS_PORTS);
  } else if (ui.settings_page == 2) {
    ui_label(ui.content,
             12,
             28,
             296,
             &lv_font_montserrat_10,
             "Shares the whole SD card. Protection off allows writes.",
             false);
    ui_setting_button("", 8, 41, APP_UI_WRITE_PROTECT);
    ui_setting_button("", 164, 41, APP_UI_UPLOAD_MODE);
    ui_label(ui.content,
             12,
             70,
             296,
             &lv_font_montserrat_10,
             "On low battery, when not charging",
             false);
    ui_setting_button("Lock at 5%", 8, 83, SETTINGS_BATTERY_LOCK);
    ui_setting_button("Power off at 0%", 164, 83, SETTINGS_BATTERY_DRAIN);
    ui_label(ui.content,
             12,
             113,
             296,
             &lv_font_montserrat_10,
             "5%: new changes wait for the charger.\n0%: files are closed "
             "before power-off.",
             true);
    for (unsigned i = 4; i < ui.button_count; ++i) {
      lv_obj_set_height(ui.buttons[i], 28);
    }
  } else if (ui.logs_subpage == 1) {
    ui_label(
        ui.content, 12, 28, 296, &lv_font_montserrat_10, "On screen", false);
    ui_setting_button("", 8, 41, SETTINGS_LOG_THEME);
    lv_obj_set_width(ui.buttons[4], 304);
    ui_setting_button("", 8, 73, EDIT_SCROLLBACK);
    ui_label(ui.content,
             12,
             105,
             296,
             &lv_font_montserrat_10,
             "Colors show in the log above right away.\nB: Back to Logs "
             "settings.",
             true);
    for (unsigned i = 4; i < ui.button_count; ++i) {
      lv_obj_set_height(ui.buttons[i], 28);
    }
  } else {
    ui_label(
        ui.content, 12, 28, 296, &lv_font_montserrat_10, "On screen", false);
    ui_level_create(8, 41, false);
    ui_setting_button("Appearance", 164, 41, SETTINGS_LOG_APPEARANCE);
    ui_label(
        ui.content, 12, 70, 296, &lv_font_montserrat_10, "On SD card", false);
    ui_setting_button("", 8, 83, APP_UI_FILE_TOGGLE);
    ui_level_create(164, 83, true);
    ui_setting_button("", 8, 113, EDIT_LOG_SIZE);
    ui_count_create(164, 113, false);
    for (unsigned i = 4; i < ui.button_count; ++i) {
      lv_obj_set_height(ui.buttons[i], 28);
    }
  }
  ui.status =
      ui_label(ui.content, 12, 144, 146, &lv_font_montserrat_10, "", true);
  ui_page_button("Save settings", 164, 144, APP_UI_SAVE_SETTINGS);
  lv_obj_set_height(ui.buttons[ui.button_count - 1], 28);
  // Section coordinates include the tab bar. Translate direct children once,
  // rather than adding a clipping/offset container and another redraw frame.
  for (uint32_t i = 0; i < lv_obj_get_child_count(ui.content); ++i) {
    lv_obj_t *child = lv_obj_get_child(ui.content, i);
    lv_obj_set_y(child, lv_obj_get_style_y(child, 0) - 28);
  }
}

void ui_settings_refresh(void) {
  char text[192];
  if (ui.settings_page == 0) {
    unsigned percent =
        (unsigned)(ui.settings.values.brightness * 100.0f + 0.5f);
    snprintf(text, sizeof(text), "Brightness %u%%", percent);
    ui_set_text(ui.caption,
                ui.settings.available ? text : "Brightness unavailable");
    lv_slider_set_value(ui.brightness_slider, percent, LV_ANIM_OFF);
    ui_enabled(ui.brightness_slider,
               ui.settings.available && !ui.settings.saving);
    uint32_t seconds = ui.settings.values.screen_timeout_seconds;
    if (seconds >= 60) {
      snprintf(text,
               sizeof(text),
               "Screen off: %lu min",
               (unsigned long)(seconds / 60));
    } else {
      snprintf(text,
               sizeof(text),
               "%s",
               seconds ? "Screen off: 30 sec" : "Screen off: Never");
    }
    ui_setting_text(ui.buttons[6], text);
    // The first settings snapshot can arrive while General is already
    // open. Wait for its deferred rebuild before touching the extra row.
    if (ui.settings.performance_control && ui.button_count == 9) {
      ui_setting_checked(ui.buttons[7], ui.settings.values.new3ds_boost);
      ui_setting_text(ui.buttons[7], "Performance boost (New models only)");
    }
    // Show the staged choice. Until Save, the active clock can still
    // use its previous zone; the shared settings status explains that delay.
    if (!ui.settings.available) {
      ui_set_text(ui.body, "Timezone unavailable");
    } else if (ui.settings.values.timezone[0]) {
      ui_set_text(ui.body, ui.settings.values.timezone);
    } else {
      int32_t offset = ui.settings.values.timezone_offset_minutes;
      unsigned minutes = (unsigned)(offset < 0 ? -(int64_t)offset : offset);
      snprintf(text,
               sizeof(text),
               "UTC%c%02u:%02u (fixed offset)",
               offset < 0 ? '-' : '+',
               minutes / 60,
               minutes % 60);
      ui_set_text(ui.body, text);
    }
  } else if (ui.settings_page == 1 && ui.ftp_subpage == 1) {
    snprintf(text,
             sizeof(text),
             "First: %lu",
             (unsigned long)ui.settings.values.passive_first);
    ui_setting_text(ui.buttons[4], text);
    snprintf(text,
             sizeof(text),
             "Last: %lu",
             (unsigned long)ui.settings.values.passive_last);
    ui_setting_text(ui.buttons[5], text);
  } else if (ui.settings_page == 1 && ui.ftp_subpage == 2) {
    snprintf(text,
             sizeof(text),
             "Username: %s",
             ui.settings.username[0] ? ui.settings.username : "Not configured");
    ui_set_text(ui.caption, text);
  } else if (ui.settings_page == 1) {
    snprintf(text,
             sizeof(text),
             "Name: %s",
             ui.settings.values.mdns_hostname[0]
                 ? ui.settings.values.mdns_hostname
                 : "Off");
    ui_setting_text(ui.buttons[5], text);
    snprintf(text,
             sizeof(text),
             "Port: %lu",
             (unsigned long)ui.settings.values.port);
    ui_setting_text(ui.buttons[6], text);
  } else if (ui.settings_page == 2) {
    ui_setting_checked(ui.buttons[4], ui.settings.values.write_protect);
    ui_setting_text(ui.buttons[4],
                    ui.settings.values.write_protect ? "Protection: On"
                                                     : "Protection: Off");
    ui_setting_text(ui.buttons[5],
                    ui.settings.values.direct_uploads ? "Upload: Direct"
                                                      : "Upload: Staged");
    ui_setting_checked(ui.buttons[6], ui.settings.values.low_battery_lock);
    ui_setting_checked(ui.buttons[7],
                       ui.settings.values.critical_battery_drain);
  } else if (ui.logs_subpage == 1) {
    snprintf(text,
             sizeof(text),
             "Theme: %s",
             ui_log_theme_name(ui.settings.values.log_theme));
    ui_setting_text(ui.buttons[4], text);
    snprintf(text,
             sizeof(text),
             "Screen log: %lu KiB",
             (unsigned long)(ui.settings.values.scrollback_bytes / 1024));
    ui_setting_text(ui.buttons[5], text);
  } else {
    ui_setting_checked(ui.buttons[6], ui.settings.values.log_file);
    ui_setting_text(
        ui.buttons[6],
        ui.settings.values.log_file ? "File log: On" : "File log: Off");
    uint32_t bytes = ui.settings.values.log_file_max_bytes;
    snprintf(text,
             sizeof(text),
             "File size: %lu.%lu %s",
             (unsigned long)(bytes >= 1048576 ? bytes / 1048576 : bytes / 1024),
             (unsigned long)(bytes >= 1048576 ? (bytes % 1048576) * 10 / 1048576
                                              : (bytes % 1024) * 10 / 1024),
             bytes >= 1048576 ? "MiB" : "KiB");
    ui_setting_text(ui.buttons[8], text);
  }
  ui_set_text(ui.status,
              ui.settings.available ? ui.settings.status
                                    : "Waiting for configuration.");
  unsigned save = ui.button_count - 1;
  ui_button_text(ui.buttons[save],
                 ui.settings.saving ? "Saving..." : "Save settings");
  for (unsigned i = 0; i < ui.button_count; ++i) {
    ui_enabled(ui.buttons[i], ui.settings.available && !ui.settings.saving);
  }
  ui_settings_controls_refresh();
  ui_enabled(ui.buttons[save],
             ui.settings.available && !ui.settings.saving && ui.settings.dirty);
}
