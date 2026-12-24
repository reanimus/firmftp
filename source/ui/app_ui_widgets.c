/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include <string.h>
#include <stdio.h>

lv_obj_t *ui_progress_bar(
    lv_obj_t *parent, int x, int y, int width, int height) {
  lv_obj_t *bar = lv_bar_create(parent);
  lv_obj_set_pos(bar, x, y);
  lv_obj_set_size(bar, width, height);
  lv_bar_set_range(bar, 0, 100);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0xd5e5ee), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0x159bd1), LV_PART_INDICATOR);
  return bar;
}

lv_obj_t *ui_area(
    lv_obj_t *parent, int x, int y, int width, int height, bool card) {
  lv_obj_t *object = lv_obj_create(parent);
  lv_obj_set_pos(object, x, y);
  lv_obj_set_size(object, width, height);
  lv_obj_set_style_pad_all(object, 0, 0);
  lv_obj_set_style_border_width(object, card ? 1 : 0, 0);
  lv_obj_set_style_border_color(object, lv_color_hex(0xd5e1e8), 0);
  lv_obj_set_style_radius(object, card ? 12 : 0, 0);
  lv_obj_set_style_bg_color(object, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_bg_opa(object, card ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_scrollable(object, false);
  return object;
}
lv_obj_t *ui_label(lv_obj_t *parent,
                   int x,
                   int y,
                   int width,
                   const lv_font_t *font,
                   const char *text,
                   bool wrap) {
  lv_obj_t *object = lv_label_create(parent);
  lv_obj_set_pos(object, x, y);
  lv_obj_set_width(object, width);
  lv_obj_set_style_text_font(object, font, 0);
  if (!wrap) {
    lv_obj_set_height(object, font->line_height + 2);
    lv_label_set_long_mode(object, LV_LABEL_LONG_MODE_DOTS);
  }
  lv_label_set_text(object, text);
  return object;
}
/* Avoid invalidation and heap churn on unchanged 250 ms snapshots. */
void ui_set_text(lv_obj_t *object, const char *text) {
  if (object && strcmp(lv_label_get_text(object), text)) {
    lv_label_set_text(object, text);
  }
}
void ui_enabled(lv_obj_t *object, bool value) {
  if (value) {
    lv_obj_remove_state(object, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(object, LV_STATE_DISABLED);
  }
}
lv_obj_t *ui_button(lv_obj_t *parent,
                    const char *text,
                    int x,
                    int y,
                    int width,
                    int height,
                    unsigned action) {
  lv_obj_t *object = lv_button_create(parent);
  lv_obj_set_pos(object, x, y);
  lv_obj_set_size(object, width, height);
  lv_obj_set_style_pad_all(object, 0, 0);
  lv_obj_set_click_focusable(object, false);
  lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(object, 10, 0);
  lv_obj_set_style_border_width(object, 1, 0);
  lv_obj_set_style_border_color(object, lv_color_hex(0xc4d5e0), 0);
  lv_obj_set_style_bg_color(object, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_bg_grad_color(object, lv_color_hex(0xe8f0f5), 0);
  lv_obj_set_style_bg_grad_dir(object, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_text_font(object, &lv_font_montserrat_14, 0);
  lv_obj_set_style_border_width(object, 2, LV_STATE_FOCUSED);
  lv_obj_set_style_border_color(
      object, lv_color_hex(0x159bd1), LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(object, lv_color_hex(0xc8eafa), LV_STATE_PRESSED);
  lv_obj_set_style_bg_grad_dir(object, LV_GRAD_DIR_NONE, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(object, lv_color_hex(0xe7edf1), LV_STATE_DISABLED);
  lv_obj_set_style_bg_grad_dir(object, LV_GRAD_DIR_NONE, LV_STATE_DISABLED);
  lv_obj_set_style_text_color(
      object, lv_color_hex(0x70818c), LV_STATE_DISABLED);
  lv_obj_t *caption = lv_label_create(object);
  lv_label_set_text(caption, text);
  lv_obj_center(caption);
  lv_obj_add_event_cb(
      object, ui_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)action);
  return object;
}
void ui_page_button(const char *text, int x, int y, unsigned action) {
  ui.buttons[ui.button_count++] = ui_button(ui.content,
                                            text,
                                            x,
                                            y,
                                            148,
                                            ui.page == PAGE_CONNECT    ? 34
                                            : ui.page == PAGE_SETTINGS ? 30
                                            : ui.page == PAGE_SERVER   ? 32
                                                                       : 40,
                                            action);
}
void ui_button_text(lv_obj_t *object, const char *text) {
  lv_obj_t *caption = lv_obj_get_child(object, 0);
  ui_set_text(caption, text);
  lv_obj_center(caption);
}

lv_obj_t *ui_spinner(lv_obj_t *parent, int x, int y, int size) {
  lv_obj_t *spinner = lv_spinner_create(parent);
  lv_obj_set_pos(spinner, x, y);
  lv_obj_set_size(spinner, size, size);
  lv_spinner_set_anim_params(spinner, 1000, 90);
  lv_obj_set_style_arc_width(spinner, 3, LV_PART_MAIN);
  lv_obj_set_style_arc_width(spinner, 3, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(spinner, lv_color_hex(0xd5e5ee), LV_PART_MAIN);
  lv_obj_set_style_arc_color(
      spinner, lv_color_hex(0x159bd1), LV_PART_INDICATOR);
  return spinner;
}

void ui_format_amount(char *output, size_t capacity, uint64_t bytes) {
  const char *units[] = {"B", "KiB", "MiB", "GiB"};
  unsigned unit = 0;
  uint64_t divisor = 1;
  while (unit < 3 && bytes / divisor >= 1024) {
    divisor *= 1024;
    ++unit;
  }
  if (!unit) {
    snprintf(output, capacity, "%llu B", (unsigned long long)bytes);
  } else {
    snprintf(output,
             capacity,
             "%llu.%llu %s",
             (unsigned long long)(bytes / divisor),
             (unsigned long long)((bytes % divisor) * 10 / divisor),
             units[unit]);
  }
}

void ui_setting_text(lv_obj_t *object, const char *text) {
  lv_obj_t *caption = lv_obj_get_child(object, 0);
  lv_point_t extent;
  lv_text_get_size(&extent,
                   text,
                   &lv_font_montserrat_12,
                   0,
                   0,
                   LV_COORD_MAX,
                   LV_TEXT_FLAG_NONE);
  bool toggle =
      lv_obj_get_child_count(object) > 1 &&
      lv_obj_check_type(lv_obj_get_child(object, 1), &lv_switch_class);
  int width = lv_obj_get_style_width(object, 0) - (toggle ? 40 : 28);
  lv_obj_set_style_text_font(
      caption,
      extent.x <= width ? &lv_font_montserrat_12 : &lv_font_montserrat_10,
      0);
  lv_obj_set_width(caption, width);
  lv_label_set_long_mode(caption, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_LEFT, 0);
  ui_set_text(caption, text);
  lv_obj_align(caption, LV_ALIGN_LEFT_MID, 7, 0);
}

void ui_setting_checked(lv_obj_t *object, bool checked) {
  lv_obj_t *track = lv_obj_get_child(object, 1);
  if (checked) {
    lv_obj_add_state(track, LV_STATE_CHECKED);
  } else {
    lv_obj_remove_state(track, LV_STATE_CHECKED);
  }
}

void ui_setting_button(const char *text, int x, int y, unsigned action) {
  ui_page_button(text, x, y, action);
  lv_obj_t *button = ui.buttons[ui.button_count - 1];
  lv_obj_set_style_text_font(button, &lv_font_montserrat_12, 0);
  if (action == APP_UI_FILE_TOGGLE || action == APP_UI_WRITE_PROTECT ||
      action == SETTINGS_PERFORMANCE || action == SETTINGS_BATTERY_LOCK ||
      action == SETTINGS_BATTERY_DRAIN) {
    lv_obj_t *track = lv_switch_create(button);
    // The entire row is the touch target and owns the application action.
    lv_obj_set_clickable(track, false);
    lv_obj_set_size(track, 22, 12);
    lv_obj_align(track, LV_ALIGN_RIGHT_MID, -5, 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(track, lv_color_hex(0x8599a6), LV_PART_MAIN);
    lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(track, lv_color_hex(0x8599a6), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(
        track, lv_color_hex(0x159bd1), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_bg_color(track, lv_color_hex(0xffffff), LV_PART_KNOB);
    lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(track, -2, LV_PART_KNOB);
    lv_obj_set_style_anim_duration(track, 0, LV_PART_MAIN);
    ui_setting_checked(button, false);
  } else {
    bool cycle = action == SETTINGS_SCREEN_TIMEOUT ||
                 action == SETTINGS_LOG_THEME ||
                 action == APP_UI_DISPLAY_LEVEL ||
                 action == APP_UI_FILE_LEVEL || action == APP_UI_UPLOAD_MODE;
    lv_obj_t *indicator = ui_label(button,
                                   0,
                                   0,
                                   12,
                                   &lv_font_montserrat_12,
                                   cycle ? LV_SYMBOL_REFRESH : LV_SYMBOL_RIGHT,
                                   false);
    lv_obj_set_style_text_color(indicator, lv_color_hex(0x597383), 0);
    lv_obj_align(indicator, LV_ALIGN_RIGHT_MID, -4, 0);
  }
  ui_setting_text(button, text);
}

// LVGL owns the pages and checked tab state. Absolute placement preserves the
// compact dashboard geometry; the content container retains its page flex row.
lv_obj_t *ui_tabview_create(lv_obj_t *parent, bool main_tabs) {
  lv_obj_t *view = lv_tabview_create(parent);
  lv_tabview_set_tab_bar_position(view, main_tabs ? LV_DIR_BOTTOM : LV_DIR_TOP);
  lv_obj_set_layout(view, LV_LAYOUT_NONE);
  lv_obj_set_pos(view, 0, main_tabs ? 28 : 0);
  lv_obj_set_size(view, 320, main_tabs ? 208 : 174);
  lv_obj_set_style_pad_all(view, 0, 0);
  lv_obj_set_scrollable(view, false);
  lv_obj_t *bar = lv_tabview_get_tab_bar(view);
  lv_obj_set_layout(bar, LV_LAYOUT_NONE);
  lv_obj_set_pos(bar, 8, main_tabs ? 174 : 2);
  lv_obj_set_size(bar, 304, main_tabs ? 34 : 26);
  lv_obj_set_style_pad_all(bar, 0, 0);
  lv_obj_set_style_radius(bar, main_tabs ? 17 : 13, 0);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0xdce7ee), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(bar, 1, 0);
  lv_obj_set_style_border_color(bar, lv_color_hex(0xc4d5e0), 0);
  lv_obj_set_scrollable(bar, false);
  lv_obj_t *content = lv_tabview_get_content(view);
  lv_obj_set_flex_grow(content, 0);
  lv_obj_set_pos(content, 0, main_tabs ? 0 : 28);
  lv_obj_set_size(content, 320, main_tabs ? 174 : 146);
  lv_obj_set_style_pad_all(content, 0, 0);
  lv_obj_set_style_pad_column(content, 0, 0);
  // Programmatic tab changes still scroll the container. Touch drags belong to
  // sliders and nested lists, never to the enclosing tabview.
  lv_obj_set_scrollable(content, false);
  lv_obj_set_scroll_chain(content, false);
  return view;
}

lv_obj_t *ui_tabview_add(lv_obj_t *view,
                         const char *name,
                         unsigned index,
                         bool main_tabs) {
  lv_obj_t *page = lv_tabview_add_tab(view, name);
  lv_obj_set_style_pad_all(page, 0, 0);
  lv_obj_set_scrollable(page, false);
  lv_obj_set_scroll_chain(page, false);
  lv_obj_t *button = lv_tabview_get_tab_button(view, index);
  lv_obj_set_flex_grow(button, 0);
  lv_obj_set_pos(button, 2 + index * 75, main_tabs ? 2 : 1);
  lv_obj_set_size(button, 74, main_tabs ? 28 : 22);
  lv_obj_set_click_focusable(button, false);
  lv_obj_set_style_text_font(button, &lv_font_montserrat_12, 0);
  lv_obj_set_style_radius(button, main_tabs ? 14 : 11, 0);
  lv_obj_set_style_border_width(button, 0, 0);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
  lv_obj_set_style_text_color(button, lv_color_hex(0x405b6c), 0);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(button, lv_color_hex(0x178fc5), LV_STATE_CHECKED);
  lv_obj_set_style_text_color(button, lv_color_hex(0xffffff), LV_STATE_CHECKED);
  lv_obj_set_style_outline_width(button, 1, LV_STATE_FOCUSED);
  lv_obj_set_style_outline_color(
      button, lv_color_hex(0x08638f), LV_STATE_FOCUSED);
  return page;
}
