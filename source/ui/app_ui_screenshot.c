/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"

// Keep the original dialog and its expiry alive underneath a temporary input
// shield. Approval belongs only to this view and is consumed after dispatch.
static lv_obj_t *shield, *choices[2], *notice;
static uint32_t notice_since;
static unsigned focus;
static enum {
  WAITING,
  CANCELLED,
  APPROVED
} decision;

void ui_screenshot_cancel(void) {
  if (shield) {
    lv_obj_delete(shield);
    shield = NULL;
  }
  decision = WAITING;
}

static void highlight(unsigned selected) {
  focus = selected;
  lv_obj_remove_state(choices[1 - focus], LV_STATE_FOCUSED);
  lv_obj_add_state(choices[focus], LV_STATE_FOCUSED);
}

static void confirm_private(void) {
  shield = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_opa(shield, LV_OPA_COVER, 0);
  lv_obj_t *card = ui_area(shield, 8, 20, 304, 200, true);
  ui_label(
      card, 12, 14, 280, &lv_font_montserrat_20, "Save screenshot?", false);
  ui_label(card,
           12,
           54,
           280,
           &lv_font_montserrat_16,
           "This screen may contain your password. Anyone with FTP access can "
           "read the screenshot on your SD card.",
           true);
  choices[0] = ui_button(card, "Cancel", 12, 150, 136, 38, 0);
  choices[1] = ui_button(card, "Save", 156, 150, 136, 38, 0);
  highlight(0);
}

bool ui_screenshot_click(lv_obj_t *target) {
  if (!shield) {
    return false;
  }
  if (target == choices[0] || target == choices[1]) {
    decision = target == choices[1] ? APPROVED : CANCELLED;
  }
  return true;
}

static void clear_notice(void) {
  if (notice) {
    lv_obj_delete(notice);
    notice = NULL;
  }
}

void app_ui_screenshot_notice(const char *message) {
  clear_notice();
  if (!message) {
    return;
  }
  notice = ui_label(
      lv_layer_top(), 8, 8, 304, &lv_font_montserrat_14, message, true);
  lv_obj_set_style_text_align(notice, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(notice, lv_color_white(), 0);
  lv_obj_set_style_bg_color(notice, lv_color_hex(0x254457), 0);
  lv_obj_set_style_bg_opa(notice, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_all(notice, 8, 0);
  lv_obj_set_style_radius(notice, 10, 0);
  notice_since = ui.now;
}

bool ui_screenshot_input(uint32_t down) {
  if (notice && (uint32_t)(ui.now - notice_since) >= 2000) {
    clear_notice();
  }
  if (!shield) {
    return false;
  }
  if (down & KEY_BACK) {
    decision = CANCELLED;
  } else if (down & (KEY_LEFT | KEY_RIGHT)) {
    highlight((down & KEY_RIGHT) != 0);
  } else if (down & KEY_CONFIRM) {
    decision = focus ? APPROVED : CANCELLED;
  }
  return true;
}

bool app_ui_screenshot(bool pressed) {
  if (!ui.initialized || ui.dialog == DIALOG_SD_REMOVED) {
    return false;
  }
  if (shield) {
    if (decision == WAITING) {
      return false;
    }
    bool approved = decision == APPROVED;
    ui_screenshot_cancel();
    if (!approved) {
      return false;
    }
  } else if (!pressed) {
    return false;
  } else if (ui.dialog == DIALOG_PASSWORD || ui.qr_private ||
             (ui.dialog == DIALOG_KEYBOARD && ui.keyboard_password)) {
    clear_notice();
    lv_indev_reset(NULL, NULL);
    if (ui.touching) {
      // A finger already over Save must not approve on release.
      lv_indev_wait_release(lv_indev_get_next(NULL));
    }
    confirm_private();
    lv_refr_now(NULL);
    return false;
  }

  // A closed password or private QR may still occupy the framebuffer until
  // the next refresh. Repaint synchronously after callbacks have unwound.
  clear_notice();
  for (lv_display_t *display = lv_display_get_next(NULL); display;
       display = lv_display_get_next(display)) {
    lv_obj_invalidate(lv_display_get_screen_active(display));
  }
  lv_refr_now(NULL);
  return true;
}
