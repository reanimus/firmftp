/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include <string.h>
#include <stdio.h>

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
