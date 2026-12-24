/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include <stdio.h>
#include <string.h>

static bool editable(void) {
  return ui.settings.available && !ui.settings.saving &&
         ui.action != APP_UI_SHUTDOWN;
}

static void focus_control(lv_obj_t *control) {
  for (unsigned i = 0; i < ui.button_count; ++i) {
    if (ui.buttons[i] == control) {
      ui.focus[ui.page] = i;
      break;
    }
  }
  ui_refresh_focus();
}

static void stage_edit(void) {
  if (!ui.settings_edit_ready) {
    ui.settings_edit = ui.settings.values;
  }
  ui.settings_edit_ready = true;
  ui.action = APP_UI_EDIT_SETTINGS;
}

static void level_event(lv_event_t *event) {
  if (!editable()) {
    return;
  }
  lv_obj_t *dropdown = lv_event_get_target_obj(event);
  for (unsigned i = 0; i < 2; ++i) {
    lv_obj_t *other = ui.level_dropdowns[i];
    if (other && other != dropdown && lv_dropdown_is_open(other)) {
      uint32_t key = LV_KEY_ESC;
      lv_obj_send_event(other, LV_EVENT_KEY, &key);
    }
  }
  focus_control(dropdown);
  if (lv_event_get_code(event) == LV_EVENT_VALUE_CHANGED) {
    stage_edit();
    uint32_t level = lv_dropdown_get_selected(dropdown);
    if (dropdown == ui.level_dropdowns[1]) {
      ui.settings_edit.file_level = level;
    } else {
      ui.settings_edit.display_level = level;
    }
  }
}

void ui_level_create(int x, int y, bool file) {
  lv_obj_t *dropdown = lv_dropdown_create(ui.content);
  ui.level_dropdowns[file] = dropdown;
  ui.buttons[ui.button_count++] = dropdown;
  lv_obj_set_pos(dropdown, x, y);
  lv_obj_set_size(dropdown, 148, 28);
  lv_dropdown_set_options_static(dropdown, "Error\nWarning\nInfo\nDebug");
  lv_obj_set_style_text_font(dropdown, &lv_font_montserrat_12, 0);
  lv_obj_set_style_bg_opa(dropdown, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(dropdown, lv_color_hex(0xf8fbfd), 0);
  lv_obj_set_style_border_width(dropdown, 1, 0);
  lv_obj_set_style_border_color(dropdown, lv_color_hex(0xc4d5e0), 0);
  lv_obj_set_style_radius(dropdown, 7, 0);
  lv_obj_set_style_border_width(dropdown, 2, LV_STATE_FOCUSED);
  lv_obj_set_style_border_color(
      dropdown, lv_color_hex(0x159bd1), LV_STATE_FOCUSED);
  lv_obj_set_style_text_color(
      dropdown, lv_color_hex(0x70818c), LV_STATE_DISABLED);
  lv_obj_set_style_pad_hor(dropdown, 7, 0);
  lv_obj_set_style_pad_ver(dropdown, 5, 0);
  lv_obj_t *list = lv_dropdown_get_list(dropdown);
  lv_obj_set_style_text_font(list, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_line_space(list, 10, 0);
  lv_obj_set_style_pad_all(list, 6, 0);
  lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(list, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_border_width(list, 1, 0);
  lv_obj_set_style_border_color(list, lv_color_hex(0x159bd1), 0);
  lv_obj_set_style_radius(list, 6, 0);
  // LVGL paints the selected row across the list's full width, after the
  // list's own border. Draw the border last and clip the two corner strips
  // to the rounded outline, so the highlight stays inside it.
  lv_obj_set_style_border_post(list, true, 0);
  lv_obj_set_style_clip_corner(list, true, 0);
  lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SELECTED);
  lv_obj_set_style_bg_color(list, lv_color_hex(0xc8eafa), LV_PART_SELECTED);
  lv_obj_add_event_cb(dropdown, level_event, LV_EVENT_PRESSED, NULL);
  lv_obj_add_event_cb(dropdown, level_event, LV_EVENT_VALUE_CHANGED, NULL);
}

void ui_settings_close_choices(void) {
  for (unsigned i = 0; i < 2; ++i) {
    if (ui.level_dropdowns[i] && lv_dropdown_is_open(ui.level_dropdowns[i])) {
      uint32_t key = LV_KEY_ESC;
      lv_obj_send_event(ui.level_dropdowns[i], LV_EVENT_KEY, &key);
    }
  }
}

static void count_step(bool increase) {
  if (!editable()) {
    return;
  }
  ui_settings_close_choices();
  focus_control(ui.count_row);
  int32_t previous = lv_spinbox_get_value(ui.count_spinbox);
  if (increase) {
    lv_spinbox_increment(ui.count_spinbox);
  } else {
    lv_spinbox_decrement(ui.count_spinbox);
  }
  int32_t value = lv_spinbox_get_value(ui.count_spinbox);
  if (value != previous) {
    stage_edit();
    if (ui.count_sessions) {
      ui.settings_edit.max_sessions = (uint32_t)value;
    } else {
      ui.settings_edit.log_keep_files = (uint32_t)value;
    }
  }
  ui_enabled(ui.count_less, value > 1);
  ui_enabled(ui.count_more, value < 32);
}

static void count_event(lv_event_t *event) {
  count_step(lv_event_get_target_obj(event) == ui.count_more);
}

static void count_focus(lv_event_t *event) {
  (void)event;
  ui_settings_close_choices();
  focus_control(ui.count_row);
}

void ui_count_create(int x, int y, bool sessions) {
  ui.count_sessions = sessions;
  ui.count_row = ui_area(ui.content, x, y, 148, 28, true);
  ui.buttons[ui.button_count++] = ui.count_row;
  // Keep the content box fixed when focus changes. The segments fill its
  // 144x24 interior, and the outer border is drawn above child backgrounds.
  lv_obj_set_style_border_width(ui.count_row, 2, 0);
  lv_obj_set_style_border_post(ui.count_row, true, 0);
  lv_obj_set_style_border_color(
      ui.count_row, lv_color_hex(0x159bd1), LV_STATE_FOCUSED);
  lv_obj_set_style_radius(ui.count_row, 7, 0);
  lv_obj_set_style_clip_corner(ui.count_row, true, 0);
  lv_obj_set_clickable(ui.count_row, true);
  lv_obj_add_event_cb(ui.count_row, count_focus, LV_EVENT_CLICKED, NULL);
  ui_label(ui.count_row,
           4,
           6,
           50,
           &lv_font_montserrat_10,
           sessions ? "Sessions" : "Keep files",
           false);
  ui.count_spinbox = lv_spinbox_create(ui.count_row);
  lv_obj_set_pos(ui.count_spinbox, 84, 3);
  lv_obj_set_size(ui.count_spinbox, 32, 18);
  lv_spinbox_set_range(ui.count_spinbox, 1, 32);
  lv_spinbox_set_rollover(ui.count_spinbox, false);
  lv_spinbox_set_digit_format(ui.count_spinbox, 2, 0);
  lv_spinbox_set_step(ui.count_spinbox, 1);
  lv_obj_set_style_text_font(ui.count_spinbox, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_align(ui.count_spinbox, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_all(ui.count_spinbox, 0, 0);
  lv_obj_set_style_border_width(ui.count_spinbox, 0, 0);
  lv_obj_set_style_opa(ui.count_spinbox, LV_OPA_TRANSP, LV_PART_CURSOR);
  // The row owns navigation. Touch edits use the explicit +/- targets.
  lv_obj_set_clickable(ui.count_spinbox, false);
  ui.count_less = ui_button(ui.count_row, "-", 56, 0, 28, 24, 0);
  ui.count_more = ui_button(ui.count_row, "+", 116, 0, 28, 24, 0);
  // Square segments meet the value and outer edge without pill-shaped gaps.
  lv_obj_t *steps[] = {ui.count_less, ui.count_more};
  for (unsigned i = 0; i < 2; ++i) {
    lv_obj_set_style_radius(steps[i], 0, 0);
    lv_obj_set_style_border_side(
        steps[i],
        i ? LV_BORDER_SIDE_LEFT : LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_RIGHT,
        0);
  }
  lv_obj_remove_event_cb(ui.count_less, ui_clicked);
  lv_obj_remove_event_cb(ui.count_more, ui_clicked);
  lv_obj_add_event_cb(ui.count_less, count_event, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(ui.count_more, count_event, LV_EVENT_CLICKED, NULL);
}

void ui_settings_controls_refresh(void) {
  static const char *const names[] = {"Error", "Warning", "Info", "Debug"};
  for (unsigned i = 0; i < 2; ++i) {
    lv_obj_t *dropdown = ui.level_dropdowns[i];
    if (!dropdown) {
      continue;
    }
    if (!editable()) {
      ui_settings_close_choices();
    }
    // Snapshot refresh must not reset the highlighted, uncommitted option.
    if (!lv_dropdown_is_open(dropdown)) {
      unsigned level =
          i ? ui.settings.values.file_level : ui.settings.values.display_level;
      if (lv_dropdown_get_selected(dropdown) != (level & 3)) {
        lv_dropdown_set_selected(dropdown, level & 3);
      }
      char caption[32];
      snprintf(caption,
               sizeof(caption),
               "%s: %s",
               i ? "File" : "Display",
               names[level & 3]);
      const char *previous = lv_dropdown_get_text(dropdown);
      if (!previous || strcmp(previous, caption)) {
        lv_dropdown_set_text(dropdown, caption);
      }
    }
  }
  if (ui.count_spinbox) {
    uint32_t value = ui.count_sessions ? ui.settings.values.max_sessions
                                       : ui.settings.values.log_keep_files;
    if (lv_spinbox_get_value(ui.count_spinbox) != (int32_t)value) {
      lv_spinbox_set_value(ui.count_spinbox, (int32_t)value);
    }
    ui_enabled(ui.count_spinbox, editable());
    ui_enabled(ui.count_less, editable() && value > 1);
    ui_enabled(ui.count_more, editable() && value < 32);
  }
}

bool ui_settings_controls_poll(uint32_t down, uint32_t direction) {
  if (ui.page != PAGE_SETTINGS || ui.dialog != DIALOG_NONE || ui.logs) {
    return false;
  }
  for (unsigned i = 0; i < 2; ++i) {
    lv_obj_t *dropdown = ui.level_dropdowns[i];
    if (dropdown && lv_dropdown_is_open(dropdown)) {
      uint32_t key = 0;
      if (down & KEY_BACK) {
        key = LV_KEY_ESC;
      } else if (down & KEY_CONFIRM) {
        key = LV_KEY_ENTER;
      } else if (down & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) {
        key = direction == KEY_UP || direction == KEY_LEFT ? LV_KEY_UP
                                                           : LV_KEY_DOWN;
      }
      if (key) {
        lv_obj_send_event(dropdown, LV_EVENT_KEY, &key);
      }
      return true;
    }
  }
  if (!editable() || !ui.button_count) {
    return false;
  }
  lv_obj_t *focused = ui.buttons[ui.focus[ui.page]];
  if (focused == ui.count_row && (down & (KEY_LEFT | KEY_RIGHT))) {
    count_step(direction == KEY_RIGHT);
    return true;
  }
  if ((focused == ui.level_dropdowns[0] || focused == ui.level_dropdowns[1]) &&
      (down & KEY_CONFIRM)) {
    lv_dropdown_open(focused);
    return true;
  }
  return false;
}
