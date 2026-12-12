/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include <string.h>

void app_ui_confirm_interruption(void) {
  if (!ui.initialized || ui.shutdown.interrupting) {
    return;
  }
  // A successful settings save may have brought us here from its own dialog.
  // Replacing it does not cancel any accepted work.
  ui_close_dialog();
  ui.action = APP_UI_NONE;
  ui.shutdown = (UiShutdownView){.logs = ui.logs, .interrupting = true};
  ui.logs = false;
  app_ui_log_focus(false);
  ui.dialog = DIALOG_SHUTDOWN;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_COVER, 0);
  lv_obj_t *card = ui_area(ui.overlay, 8, 8, 304, 224, true);
  ui_label(card, 12, 12, 280, &lv_font_montserrat_20, "Stop transfers?", false);
  ui.dialog_body =
      ui_label(card,
               12,
               48,
               280,
               &lv_font_montserrat_14,
               "Powering off will disconnect clients and interrupt active "
               "transfers.\n\nCancel to let them finish.",
               true);
  ui.dialog_buttons[0] = ui_button(card,
                                   "Stop transfers and power off",
                                   12,
                                   136,
                                   280,
                                   34,
                                   APP_UI_CONFIRM_INTERRUPTION);
  lv_obj_set_style_text_color(ui.dialog_buttons[0], lv_color_hex(0x9c4545), 0);
  ui.dialog_buttons[1] =
      ui_button(card, "Cancel", 12, 178, 280, 34, CLOSE_DIALOG);
  ui.dialog_count = 2;
  ui.dialog_focus = 1;
  ui_refresh_focus();
}

void ui_shutdown_request(void) {
  if (ui.dialog == DIALOG_SHUTDOWN || ui.action == APP_UI_SHUTDOWN) {
    return;
  }
  ui_close_dialog();
  if (!ui.settings.dirty && !ui.settings.saving) {
    ui.action = APP_UI_SHUTDOWN;
    return;
  }
  ui.shutdown = (UiShutdownView){.logs = ui.logs};
  ui.logs = false;
  app_ui_log_focus(false);
  ui.dialog = DIALOG_SHUTDOWN;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_COVER, 0);
  lv_obj_t *card = ui_area(ui.overlay, 8, 8, 304, 224, true);
  ui_label(card, 12, 10, 280, &lv_font_montserrat_20, "Power off?", false);
  ui.dialog_body =
      ui_label(card, 12, 42, 280, &lv_font_montserrat_12, "", true);
  ui.dialog_viewport = NULL;
  ui.dialog_buttons[0] = ui_button(
      card, "Save and power off", 12, 100, 280, 32, APP_UI_SAVE_AND_SHUTDOWN);
  ui.dialog_buttons[1] = ui_button(
      card, "Discard and power off", 12, 138, 280, 32, SHUTDOWN_DISCARD);
  ui.dialog_buttons[2] =
      ui_button(card, "Cancel", 12, 176, 280, 32, CLOSE_DIALOG);
  ui.dialog_count = 3;
  ui.dialog_focus = 2;
  ui_shutdown_present();
  ui_refresh_focus();
}

void ui_shutdown_present(void) {
  if (ui.dialog != DIALOG_SHUTDOWN || ui.shutdown.interrupting) {
    return;
  }
  const char *message =
      "You have unsaved settings.\nSave or discard them before powering off.";
  if (ui.settings.saving || ui.shutdown.attempted || !ui.settings.dirty) {
    message = ui.settings.status;
  }
  ui_set_text(ui.dialog_body, message);
  ui_button_text(ui.dialog_buttons[0],
                 ui.settings.saving  ? "Wait and power off"
                 : ui.settings.dirty ? "Save and power off"
                                     : "Power off");
  ui_enabled(ui.dialog_buttons[0], ui.settings.available);
  // Once accepted, a save must finish; it cannot be discarded or rolled back.
  ui_enabled(ui.dialog_buttons[1], ui.settings.dirty && !ui.settings.saving);
}

void ui_shutdown_close(void) {
  // Use the regular close path to release widgets and clear dialog state.
  ui.dialog = DIALOG_NONE;
  ui_close_dialog();
  ui.logs = ui.shutdown.logs;
  app_ui_log_focus(ui.logs);
  memset(&ui.shutdown, 0, sizeof(ui.shutdown));
  ui.action = APP_UI_CANCEL_SHUTDOWN;
  ui_refresh_focus();
}

bool ui_shutdown_action(unsigned action) {
  if (action == APP_UI_SHUTDOWN) {
    ui_shutdown_request();
    return true;
  }
  if (ui.dialog != DIALOG_SHUTDOWN) {
    return false;
  }
  if (ui.shutdown.interrupting) {
    if (action == APP_UI_CONFIRM_INTERRUPTION || action == CLOSE_DIALOG) {
      ui_shutdown_close();
      if (action == APP_UI_CONFIRM_INTERRUPTION) {
        ui.action = APP_UI_CONFIRM_INTERRUPTION;
      }
    }
    return true;
  }
  if (action == APP_UI_SAVE_AND_SHUTDOWN) {
    ui.shutdown.attempted = true;
    ui.action = APP_UI_SAVE_AND_SHUTDOWN;
  } else if (action == SHUTDOWN_DISCARD) {
    ui_shutdown_close();
    settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
    ui.settings_edit_ready = false;
    ui.action = APP_UI_SHUTDOWN;
  } else if (action == CLOSE_DIALOG) {
    ui_shutdown_close();
  }
  return true;
}
