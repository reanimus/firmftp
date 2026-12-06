/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include <stdio.h>

void ui_ftp_restart_present(void) {
  if (!ui.settings.confirm_ftp_restart || ui.dialog == DIALOG_FTP_RESTART ||
      ui.dialog == DIALOG_SHUTDOWN) {
    return;
  }
  ui_close_dialog();
  ui.logs = false;
  app_ui_log_focus(false);
  ui.dialog = DIALOG_FTP_RESTART;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_COVER, 0);
  lv_obj_t *card = ui_area(ui.overlay, 8, 8, 304, 224, true);
  ui_label(card, 12, 10, 280, &lv_font_montserrat_20, "Restart FTP?", false);
  char message[224];
  snprintf(
      message,
      sizeof(message),
      "%u client connection%s now.\n\nApplying these settings restarts FTP. "
      "Connected clients will be disconnected and active transfers "
      "interrupted. "
      "Wi-Fi stays connected.",
      ui.settings.restart_clients,
      ui.settings.restart_clients == 1 ? "" : "s");
  ui.dialog_body =
      ui_label(card, 12, 42, 280, &lv_font_montserrat_14, message, true);
  ui.dialog_buttons[0] =
      ui_button(card, "Cancel", 8, 180, 134, 34, CLOSE_DIALOG);
  ui.dialog_buttons[1] = ui_button(
      card, "Save & restart", 150, 180, 146, 34, APP_UI_CONFIRM_FTP_SAVE);
  ui.dialog_count = 2;
  ui.dialog_focus = 0;
  ui_refresh_focus();
}
