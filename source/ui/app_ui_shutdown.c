/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include <string.h>

static lv_obj_t *shutdown_card(const char *title, bool physical) {
  ui_close_dialog();
  ui.shutdown = (UiShutdownView){.logs = ui.logs};
  ui.logs = false;
  app_ui_log_focus(false);
  ui.dialog = DIALOG_SHUTDOWN;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_COVER, 0);
  lv_obj_t *card = ui_area(ui.overlay, 8, 8, 304, 224, true);
  ui_label(
      card, 12, 10, physical ? 168 : 280, &lv_font_montserrat_20, title, false);
  if (physical) {
    lv_obj_t *hint = ui_label(
        card, 182, 16, 110, &lv_font_montserrat_12, "Release POWER", false);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_RIGHT, 0);
  }
  return card;
}

void app_ui_sd_removed(void) {
  if (!ui.initialized || ui.dialog == DIALOG_SD_REMOVED) {
    return;
  }
  // Clear any pending touch, credential view or save confirmation before
  // replacing it. The original controls must never receive a release event.
  app_ui_screen_off();
  app_ui_screenshot_notice(NULL);
  lv_obj_t *card = shutdown_card("SD card removed", false);
  ui.dialog = DIALOG_SD_REMOVED;
  ui.action = APP_UI_NONE;
  ui.page_rebuild_pending = false;
  ui.settings_edit_ready = false;
  settings_erase(&ui.keyboard_result, sizeof(ui.keyboard_result));
  lv_obj_set_hidden(ui.tabview, true);
  ui.dialog_body = ui_label(card,
                            12,
                            48,
                            280,
                            &lv_font_montserrat_14,
                            "The SD card was ejected unsafely.\n"
                            "FTP and Wi-Fi have stopped.\n\n"
                            "Recent changes may be lost.\n"
                            "Power off before reinserting it.",
                            true);
  ui.dialog_buttons[0] =
      ui_button(card, "Power off", 12, 170, 280, 40, APP_UI_SHUTDOWN);
  ui.dialog_count = 1;
  ui.dialog_focus = 0;
  ui_refresh_focus();
  ui_log_sd_removed();
}

static void confirm_power_off(bool transferring, bool physical) {
  lv_obj_t *card =
      shutdown_card(transferring ? "Stop transfers?" : "Power off?", physical);
  // Only the explicit transfer warning authorizes interruption. An idle
  // confirmation goes through the owner's fresh transfer check on acceptance.
  ui.shutdown.confirmation =
      transferring ? APP_UI_CONFIRM_INTERRUPTION : APP_UI_SHUTDOWN;
  ui.dialog_body = ui_label(
      card,
      12,
      48,
      280,
      &lv_font_montserrat_14,
      transferring ? "Active transfers will be cancelled and clients "
                     "disconnected.\n\nChoose Cancel to let transfers finish."
                   : "This will stop the FTP server and turn off your console.",
      true);
  ui.dialog_buttons[0] =
      ui_button(card,
                transferring ? "Stop transfers and power off" : "Power off",
                12,
                136,
                280,
                34,
                ui.shutdown.confirmation);
  lv_obj_set_style_text_color(ui.dialog_buttons[0], lv_color_hex(0x9c4545), 0);
  ui.dialog_buttons[1] =
      ui_button(card, "Cancel", 12, 178, 280, 34, CLOSE_DIALOG);
  ui.dialog_count = 2;
  ui.dialog_focus = 1;
  ui_refresh_focus();
}

void app_ui_confirm_interruption(void) {
  if (!ui.initialized ||
      ui.shutdown.confirmation == APP_UI_CONFIRM_INTERRUPTION) {
    return;
  }
  confirm_power_off(true, false);
  // Replacing the save prompt after a successful save isn't a cancellation.
  ui.action = APP_UI_NONE;
}

static void request_power_off(bool physical, bool transferring) {
  if (ui.dialog == DIALOG_SHUTDOWN || ui.action == APP_UI_SHUTDOWN) {
    return;
  }
  if (!ui.settings.dirty && !ui.settings.saving) {
    if (physical) {
      confirm_power_off(transferring, true);
    } else {
      ui_close_dialog();
      ui.action = APP_UI_SHUTDOWN;
    }
    return;
  }
  lv_obj_t *card = shutdown_card("Power off?", physical);
  ui.dialog_body =
      ui_label(card, 12, 42, 280, &lv_font_montserrat_12, "", true);
  if (transferring) {
    ui_label(card,
             12,
             78,
             280,
             &lv_font_montserrat_12,
             "Active transfers will be cancelled.",
             false);
  }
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

void app_ui_power_pressed(bool transferring) {
  if (!ui.initialized || ui.dialog == DIALOG_SD_REMOVED) {
    return;
  }
  // A touch that began before the press must not activate a dialog button.
  lv_indev_reset(NULL, NULL);
  request_power_off(true, transferring);
}

void ui_shutdown_present(void) {
  if (ui.dialog != DIALOG_SHUTDOWN || ui.shutdown.confirmation != APP_UI_NONE) {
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
  if (ui.dialog != DIALOG_SHUTDOWN) {
    if (action != APP_UI_SHUTDOWN) {
      return false;
    }
    request_power_off(false, false);
    return true;
  }
  AppUiAction confirmation = ui.shutdown.confirmation;
  if (confirmation != APP_UI_NONE) {
    if (action == confirmation || action == CLOSE_DIALOG) {
      ui_shutdown_close();
      if (action == confirmation) {
        ui.action = confirmation;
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
