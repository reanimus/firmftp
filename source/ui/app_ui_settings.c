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
void ui_count_open(void) {
  ui_close_dialog();
  ui.dialog = DIALOG_COUNT;
  ui.log_count = ui.settings.values.log_keep_files;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, true);
  ui_label(ui.overlay,
           16,
           16,
           288,
           &lv_font_montserrat_20,
           "Retained log files",
           false);
  char text[32];
  snprintf(text, sizeof(text), "%u files", ui.log_count);
  ui.dialog_body =
      ui_label(ui.overlay, 100, 78, 120, &lv_font_montserrat_20, text, false);
  lv_obj_set_style_text_align(ui.dialog_body, LV_TEXT_ALIGN_CENTER, 0);
  ui.dialog_buttons[0] = ui_button(ui.overlay, "-", 16, 68, 64, 44, COUNT_LESS);
  ui.dialog_buttons[1] =
      ui_button(ui.overlay, "+", 240, 68, 64, 44, COUNT_MORE);
  ui_label(
      ui.overlay,
      16,
      132,
      288,
      &lv_font_montserrat_12,
      "1-32 files, including the current log.\nDone keeps the edit; B cancels.",
      true);
  ui.dialog_buttons[2] =
      ui_button(ui.overlay, "Cancel", 16, 186, 136, 38, CLOSE_DIALOG);
  ui.dialog_buttons[3] =
      ui_button(ui.overlay, "Done", 168, 186, 136, 38, COUNT_DONE);
  ui.dialog_count = 4;
  ui.dialog_focus = 0;
  ui_enabled(ui.dialog_buttons[0], ui.log_count > 1);
  ui_enabled(ui.dialog_buttons[1], ui.log_count < LOG_FILE_MAX_COUNT);
  ui_refresh_focus();
}
void ui_settings_build(void) {
  static const char *const sections[] = {"Screen", "FTP", "Files", "Logs"};
  for (unsigned i = 0; i < 4; ++i) {
    lv_obj_t *section = ui_button(
        ui.content, sections[i], 8 + i * 77, 2, 73, 26, SETTINGS_SCREEN + i);
    ui.buttons[ui.button_count++] = section;
    lv_obj_set_style_text_font(section, &lv_font_montserrat_12, 0);
    lv_obj_set_style_bg_color(
        section, lv_color_hex(i == ui.settings_page ? 0xc8eafa : 0xf8fbfd), 0);
  }
  if (ui.settings_page == 0) {
    lv_obj_t *card = ui_area(ui.content, 8, 34, 304, 48, true);
    ui.caption = ui_label(card, 12, 8, 280, &lv_font_montserrat_12, "", false);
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
    ui_page_button("", 8, 90, APP_UI_DISPLAY_LEVEL);
    ui_page_button("Timezone...", 164, 90, EDIT_TIMEZONE);
  } else if (ui.settings_page == 1 && ui.ftp_subpage == 1) {
    ui_page_button("", 8, 34, EDIT_PASSIVE_FIRST);
    ui_page_button("", 164, 34, EDIT_PASSIVE_LAST);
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
    ui_page_button("Username...", 8, 66, EDIT_USERNAME);
    ui_page_button("Password...", 164, 66, EDIT_PASSWORD);
    ui_label(ui.content,
             12,
             103,
             296,
             &lv_font_montserrat_10,
             "Password is never displayed here.\nB: Back to FTP settings.",
             true);
  } else if (ui.settings_page == 1) {
    ui_page_button("Login...", 8, 34, SETTINGS_LOGIN);
    ui_page_button("", 164, 34, EDIT_HOSTNAME);
    ui_page_button("", 8, 66, EDIT_PORT);
    ui_page_button("", 164, 66, EDIT_SESSIONS);
    ui_page_button("Data ports...", 8, 98, SETTINGS_PORTS);
  } else if (ui.settings_page == 2) {
    ui_label(ui.content,
             12,
             38,
             296,
             &lv_font_montserrat_14,
             "The whole SD card is shared.",
             false);
    ui_page_button("", 8, 66, APP_UI_WRITE_PROTECT);
    ui_page_button("", 164, 66, APP_UI_UPLOAD_MODE);
    ui_label(
        ui.content,
        12,
        101,
        296,
        &lv_font_montserrat_10,
        "Protection off: writes are always allowed.\nSave, then restart to "
        "apply.",
        true);
  } else {
    ui_page_button("", 8, 34, APP_UI_FILE_TOGGLE);
    ui_page_button("", 164, 34, APP_UI_FILE_LEVEL);
    ui_page_button("", 8, 66, EDIT_LOG_SIZE);
    ui_page_button("", 164, 66, EDIT_LOG_COUNT);
    ui_page_button("", 8, 98, EDIT_SCROLLBACK);
    ui_label(ui.content,
             168,
             103,
             140,
             &lv_font_montserrat_10,
             "Storage changes:\nsave, then restart.",
             true);
  }
  ui.status =
      ui_label(ui.content, 12, 130, 146, &lv_font_montserrat_10, "", true);
  ui_page_button("Save settings", 164, 134, APP_UI_SAVE_SETTINGS);
}

void ui_settings_refresh(void) {
  char text[192];
  static const char *const names[] = {"Error", "Warn", "Info", "Debug"};
  if (ui.settings_page == 0) {
    unsigned percent =
        (unsigned)(ui.settings.values.brightness * 100.0f + 0.5f);
    snprintf(text, sizeof(text), "Brightness %u%%", percent);
    ui_set_text(ui.caption,
                ui.settings.available ? text : "Brightness unavailable");
    lv_slider_set_value(ui.brightness_slider, percent, LV_ANIM_OFF);
    ui_enabled(ui.brightness_slider,
               ui.settings.available && !ui.settings.saving);
    snprintf(text,
             sizeof(text),
             "Display: %s",
             names[ui.settings.values.display_level & 3]);
    ui_button_text(ui.buttons[5], text);
  } else if (ui.settings_page == 1 && ui.ftp_subpage == 1) {
    snprintf(text,
             sizeof(text),
             "First: %lu",
             (unsigned long)ui.settings.values.passive_first);
    ui_button_text(ui.buttons[4], text);
    snprintf(text,
             sizeof(text),
             "Last: %lu",
             (unsigned long)ui.settings.values.passive_last);
    ui_button_text(ui.buttons[5], text);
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
    ui_button_text(ui.buttons[5], text);
    lv_obj_t *caption = lv_obj_get_child(ui.buttons[5], 0);
    lv_obj_set_width(caption, 132);
    lv_label_set_long_mode(caption, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
    snprintf(text,
             sizeof(text),
             "Port: %lu",
             (unsigned long)ui.settings.values.port);
    ui_button_text(ui.buttons[6], text);
    snprintf(text,
             sizeof(text),
             "Sessions: %lu",
             (unsigned long)ui.settings.values.max_sessions);
    ui_button_text(ui.buttons[7], text);
  } else if (ui.settings_page == 2) {
    ui_button_text(ui.buttons[4],
                   ui.settings.values.write_protect ? "Protection: On"
                                                    : "Protection: Off");
    ui_button_text(ui.buttons[5],
                   ui.settings.values.direct_uploads ? "Upload: Direct"
                                                     : "Upload: Staged");
  } else {
    ui_button_text(
        ui.buttons[4],
        ui.settings.values.log_file ? "File log: On" : "File log: Off");
    snprintf(text,
             sizeof(text),
             "Level: %s",
             names[ui.settings.values.file_level & 3]);
    ui_button_text(ui.buttons[5], text);
    uint32_t bytes = ui.settings.values.log_file_max_bytes;
    snprintf(text,
             sizeof(text),
             "Size: %lu.%lu %s",
             (unsigned long)(bytes >= 1048576 ? bytes / 1048576 : bytes / 1024),
             (unsigned long)(bytes >= 1048576 ? (bytes % 1048576) * 10 / 1048576
                                              : (bytes % 1024) * 10 / 1024),
             bytes >= 1048576 ? "MiB" : "KiB");
    ui_button_text(ui.buttons[6], text);
    snprintf(text,
             sizeof(text),
             "Keep: %lu files",
             (unsigned long)ui.settings.values.log_keep_files);
    ui_button_text(ui.buttons[7], text);
    snprintf(text,
             sizeof(text),
             "History: %lu KiB",
             (unsigned long)(ui.settings.values.scrollback_bytes / 1024));
    ui_button_text(ui.buttons[8], text);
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
  ui_enabled(ui.buttons[save],
             ui.settings.available && !ui.settings.saving && ui.settings.dirty);
}
