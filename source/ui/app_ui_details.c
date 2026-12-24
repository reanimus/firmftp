/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include "release_version.h"
#include <stdio.h>
#include <string.h>

// Login, server, update and time dialogs. Each lays copied snapshot values out
// as labelled tiles on one fixed card, so nothing scrolls. The views own
// widgets only: app_ui.c closes them and erases a revealed password.

enum {
  kInk = 0x263e50,
  kMuted = 0x597383,
  kBlue = 0x087eaf,
  kGreen = 0x22794c,
  kAmber = 0x9a6200,
  kRed = 0xb3261e,
  kTile = 0xf3f7fa,
  kLineSpace = 2,
  kRevealSeconds = 30
};

// Largest first. A value starts at the size its tile was drawn for and steps
// down until the text fits.
enum {
  kSize20,
  kSize16,
  kSize14,
  kSize12,
  kSize10,
  kSizes
};
static const lv_font_t *const sizes[kSizes] = {&lv_font_montserrat_20,
                                               &lv_font_montserrat_16,
                                               &lv_font_montserrat_14,
                                               &lv_font_montserrat_12,
                                               &lv_font_montserrat_10};

static lv_obj_t *open_card(UiDialog dialog, const char *title) {
  ui_close_dialog();
  ui.dialog = dialog;
  ui.dialog_focus = 0;
  ui.detail_state = UINT32_MAX;
  /* A full-screen input shield keeps taps from reaching the page below. */
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_color(ui.overlay, lv_color_hex(0x254457), 0);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_40, 0);
  lv_obj_t *card = ui_area(ui.overlay, 8, 8, 304, 224, true);
  ui_label(card, 12, 9, 280, &lv_font_montserrat_20, title, false);
  return card;
}

// True once per distinct state, so an unchanged snapshot restyles nothing.
static bool state_changed(uint32_t state) {
  if (ui.detail_state == state) {
    return false;
  }
  ui.detail_state = state;
  return true;
}

static void tint(lv_obj_t *label, uint32_t color) {
  lv_color_t wanted = lv_color_hex(color);
  if (!lv_color_eq(lv_obj_get_style_text_color(label, LV_PART_MAIN), wanted)) {
    lv_obj_set_style_text_color(label, wanted, 0);
  }
}

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int width, int height) {
  lv_obj_t *area = ui_area(parent, x, y, width, height, true);
  lv_obj_set_style_radius(area, 8, 0);
  lv_obj_set_style_bg_color(area, lv_color_hex(kTile), 0);
  return area;
}

static lv_obj_t *note(
    lv_obj_t *parent, int x, int y, int width, unsigned size, bool wrap) {
  lv_obj_t *label = ui_label(parent, x, y, width, sizes[size], "", wrap);
  lv_obj_set_style_text_color(label, lv_color_hex(kMuted), 0);
  lv_obj_set_style_text_line_space(label, kLineSpace, 0);
  return label;
}

// A small caption above one value. Returns the value label; taller tiles
// leave room for a larger value. The label remembers its row so a smaller
// size can be centered on it.
static lv_obj_t *tile(lv_obj_t *parent,
                      int x,
                      int y,
                      int width,
                      int height,
                      const char *caption) {
  lv_obj_t *area = panel(parent, x, y, width, height);
  lv_obj_t *heading =
      ui_label(area, 9, 3, width - 18, &lv_font_montserrat_10, caption, false);
  lv_obj_set_style_text_color(heading, lv_color_hex(kMuted), 0);
  int row = height >= 44 ? 18 : 15;
  lv_obj_t *value =
      ui_label(area, 9, row, width - 18, &lv_font_montserrat_14, "", false);
  lv_obj_set_user_data(value, (void *)(intptr_t)row);
  return value;
}

static int text_width(const char *text, const lv_font_t *font) {
  lv_point_t extent;
  lv_text_get_size(&extent, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return extent.x;
}

// Show one line at the largest size, from `first` down, that fits the label.
// Text too long for every size ends in an ellipsis at the smallest.
static void fit_line(lv_obj_t *label, const char *text, unsigned first) {
  if (!strcmp(lv_label_get_text(label), text)) {
    return;
  }
  int width = lv_obj_get_style_width(label, LV_PART_MAIN);
  unsigned size = first;
  while (size + 1 < kSizes && text_width(text, sizes[size]) > width) {
    ++size;
  }
  lv_obj_set_style_text_font(label, sizes[size], 0);
  lv_obj_set_height(label, sizes[size]->line_height + 2);
  int row = (int)(intptr_t)lv_obj_get_user_data(label);
  if (row) {
    lv_obj_set_y(
        label,
        row + (sizes[first]->line_height - sizes[size]->line_height) / 2);
  }
  lv_label_set_text(label, text);
}

// The largest size, from `first` down, at which wrapped text fits the height.
static const lv_font_t *block_font(const char *text,
                                   int width,
                                   int height,
                                   unsigned first) {
  unsigned size = first;
  for (; size + 1 < kSizes; ++size) {
    lv_point_t extent;
    lv_text_get_size(
        &extent, text, sizes[size], 0, kLineSpace, width, LV_TEXT_FLAG_NONE);
    if (extent.y <= height) {
      break;
    }
  }
  return sizes[size];
}

// Wrapped text in at most `height` pixels. Text too long even at the smallest
// size keeps that height and ends in an ellipsis rather than spilling out.
static void fit_block(lv_obj_t *label,
                      const char *text,
                      int height,
                      unsigned first) {
  int width = lv_obj_get_style_width(label, LV_PART_MAIN);
  const lv_font_t *font = block_font(text, width, height, first);
  lv_point_t extent;
  lv_text_get_size(
      &extent, text, font, 0, kLineSpace, width, LV_TEXT_FLAG_NONE);
  bool spills = extent.y > height;
  // The usual case changes nothing; an ellipsis rewrites the label's own
  // text, so that rare case is laid out again on every snapshot.
  if (!spills && lv_obj_get_style_text_font(label, LV_PART_MAIN) == font &&
      lv_label_get_long_mode(label) == LV_LABEL_LONG_MODE_WRAP &&
      !strcmp(lv_label_get_text(label), text)) {
    return;
  }
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_height(label, spills ? height : LV_SIZE_CONTENT);
  lv_label_set_long_mode(
      label, spills ? LV_LABEL_LONG_MODE_DOTS : LV_LABEL_LONG_MODE_WRAP);
  lv_label_set_text(label, text);
}

// A round state icon. The symbol and its pale disc share one color.
static lv_obj_t *badge(lv_obj_t *parent, int x, int y) {
  lv_obj_t *disc = ui_area(parent, x, y, 24, 24, false);
  lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(disc, LV_OPA_20, 0);
  lv_obj_t *symbol = lv_label_create(disc);
  lv_obj_set_style_text_font(symbol, &lv_font_montserrat_12, 0);
  lv_label_set_text(symbol, "");
  lv_obj_center(symbol);
  return disc;
}

static void badge_show(lv_obj_t *disc, const char *symbol, uint32_t color) {
  lv_obj_t *label = lv_obj_get_child(disc, 0);
  ui_set_text(label, symbol);
  lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
  lv_obj_set_style_bg_color(disc, lv_color_hex(color), 0);
}

// ---------------------------------------------------------------- Login

enum {
  kLoginUser,
  kLoginInitial,
  kLoginPassword,
  kLoginEye,
  kLoginNote
};
enum {
  kLoginUserWidth = 226,
  kLoginUserRoom = 26,
  kLoginPasswordWidth = 262,
  kLoginPasswordRow = 18,
  kLoginPasswordRoom = 52
};

// Center the password, or its mask, in the room below the tile's caption.
static void place_password(lv_obj_t *password,
                           const char *text,
                           const lv_font_t *font) {
  lv_point_t extent;
  lv_text_get_size(&extent,
                   text,
                   font,
                   0,
                   kLineSpace,
                   kLoginPasswordWidth,
                   LV_TEXT_FLAG_NONE);
  lv_obj_set_style_text_font(password, font, 0);
  lv_obj_set_y(password,
               kLoginPasswordRow + (kLoginPasswordRoom - extent.y) / 2);
}

// A fixed count: the placeholder must not hint at the password's length.
static const char masked[] = LV_SYMBOL_BULLET
    " " LV_SYMBOL_BULLET " " LV_SYMBOL_BULLET " " LV_SYMBOL_BULLET
    " " LV_SYMBOL_BULLET " " LV_SYMBOL_BULLET " " LV_SYMBOL_BULLET
    " " LV_SYMBOL_BULLET;

// One layout for the hidden and the revealed password, so revealing changes
// the Password tile and nothing moves. Only the username and, on request,
// the password appear here; the address stays on the Connect page.
void ui_login_open(bool revealed) {
  lv_obj_t *card =
      open_card(revealed ? DIALOG_PASSWORD : DIALOG_LOGIN, "Login details");
  // A 32-byte name in wide letters takes two small lines beside the disc.
  lv_obj_t *user = tile(card, 12, 38, 280, 44, "Username");
  lv_obj_set_width(user, kLoginUserWidth);
  lv_label_set_long_mode(user, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_height(user, LV_SIZE_CONTENT);
  lv_obj_set_style_text_line_space(user, kLineSpace, 0);
  // The account's initial on a disc, as a contact card would show it.
  lv_obj_t *disc = ui_area(lv_obj_get_parent(user), 243, 8, 28, 28, false);
  lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
  lv_obj_t *initial = lv_label_create(disc);
  lv_obj_set_style_text_font(initial, &lv_font_montserrat_16, 0);
  lv_obj_set_style_text_color(initial, lv_color_hex(0xffffff), 0);
  lv_label_set_text(initial, "");
  lv_obj_center(initial);
  ui.detail[kLoginUser] = user;
  ui.detail[kLoginInitial] = initial;

  // The password may wrap: any 64-byte value fits inside this tile.
  lv_obj_t *password = tile(card, 12, 86, 280, 74, "Password");
  lv_label_set_long_mode(password, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_height(password, LV_SIZE_CONTENT);
  lv_obj_set_style_text_line_space(password, kLineSpace, 0);
  lv_obj_set_user_data(password, NULL);
  place_password(password, masked, &lv_font_montserrat_20);
  lv_label_set_text(password, revealed ? "" : masked);
  lv_obj_t *eye =
      note(lv_obj_get_parent(password), 171, 2, 100, kSize12, false);
  lv_obj_set_style_text_align(eye, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_text(eye,
                    revealed ? LV_SYMBOL_EYE_OPEN "  Visible"
                             : LV_SYMBOL_EYE_CLOSE "  Hidden");
  lv_obj_set_style_text_color(eye, lv_color_hex(revealed ? kBlue : kMuted), 0);
  ui.detail[kLoginPassword] = password;
  ui.detail[kLoginEye] = eye;

  ui.dialog_buttons[0] =
      ui_button(card, "Close", 8, 184, revealed ? 134 : 64, 32, CLOSE_DIALOG);
  if (revealed) {
    ui.dialog_bar = ui_progress_bar(card, 12, 165, 280, 4);
    lv_bar_set_range(ui.dialog_bar, 0, kRevealSeconds);
    lv_bar_set_value(ui.dialog_bar, kRevealSeconds, LV_ANIM_OFF);
    ui.detail[kLoginNote] = note(card, 12, 170, 280, kSize10, false);
    ui.dialog_buttons[1] =
        ui_button(card, "QR with login", 150, 184, 146, 32, SHOW_QR);
    ui.dialog_count = 2;
  } else {
    ui.detail[kLoginNote] = note(card, 12, 164, 280, kSize12, false);
    ui.dialog_buttons[1] =
        ui_button(card, "Show password", 78, 184, 132, 32, APP_UI_REVEAL);
    ui.dialog_buttons[2] =
        ui_button(card, "QR code", 216, 184, 80, 32, SHOW_QR);
    ui.dialog_count = 3;
  }
  ui_details_present();
  ui_refresh_focus();
}

void ui_login_reveal(void) {
  lv_obj_t *password = ui.detail[kLoginPassword];
  if (ui.dialog != DIALOG_PASSWORD || !password) {
    return;
  }
  // Borrow the private buffer: LVGL keeps no copy of the password.
  place_password(
      password,
      ui.secret,
      block_font(ui.secret, kLoginPasswordWidth, kLoginPasswordRoom, kSize20));
  lv_label_set_text_static(password, ui.secret);
  ui_details_tick();
}

static void login_present(void) {
  const AppUiSnapshot *now = &ui.snapshot;
  bool named = now->username[0] != 0;
  const char *name = named ? now->username : "Not configured";
  lv_obj_t *user = ui.detail[kLoginUser];
  if (strcmp(lv_label_get_text(user), name)) {
    const lv_font_t *font =
        block_font(name, kLoginUserWidth, kLoginUserRoom, kSize16);
    lv_point_t extent;
    lv_text_get_size(
        &extent, name, font, 0, kLineSpace, kLoginUserWidth, LV_TEXT_FLAG_NONE);
    lv_obj_set_style_text_font(user, font, 0);
    // Center whatever height results on the row a large single line uses.
    lv_obj_set_y(user, 18 + (20 - extent.y) / 2);
    lv_label_set_text(user, name);
  }
  tint(user, named ? kInk : kMuted);
  // ASCII letters only: the fonts carry no other capitals.
  char initial[2] = {named ? now->username[0] : '?', 0};
  if (initial[0] >= 'a' && initial[0] <= 'z') {
    initial[0] = (char)(initial[0] - 'a' + 'A');
  } else if ((unsigned char)initial[0] < 0x21 ||
             (unsigned char)initial[0] > 0x7e) {
    initial[0] = '?';
  }
  ui_set_text(ui.detail[kLoginInitial], initial);
  lv_obj_t *disc = lv_obj_get_parent(ui.detail[kLoginInitial]);
  lv_color_t fill = lv_color_hex(named ? 0x178fc5 : 0x8599a6);
  if (!lv_color_eq(lv_obj_get_style_bg_color(disc, LV_PART_MAIN), fill)) {
    lv_obj_set_style_bg_color(disc, fill, 0);
  }
  if (ui.dialog == DIALOG_PASSWORD) {
    return;
  }
  ui_set_text(ui.detail[kLoginNote],
              now->ready ? "Shown for 30 seconds once revealed."
                         : "Connect to Wi-Fi to show the password.");
  ui_enabled(ui.dialog_buttons[1], now->ready);
  ui_enabled(ui.dialog_buttons[2], now->ready);
  if (!now->ready) {
    ui.dialog_focus = 0;
  }
}

// ---------------------------------------------------------------- Server

enum {
  kServerStatus,
  kServerNetwork,
  kServerAbout,
  kServerPages
};
// Slots of each page, in the order its tiles are created.
enum {
  kStatusBadge,
  kStatusHeading,
  kStatusGuidance,
  kStatusFolder,
  kStatusChanges,
  kStatusClients,
  kStatusCard
};
enum {
  kNetworkName,
  kNetworkAddress,
  kNetworkPort,
  kNetworkHost,
  kNetworkSignal
};
enum {
  kAboutVersion,
  kAboutBuild,
  kAboutStage,
  kAboutResult,
  kAboutRadio,
  kAboutLast
};

static void server_present(void) {
  const AppUiSnapshot *now = &ui.snapshot;
  char text[96];
  if (ui.server_page == kServerStatus) {
    uint32_t state = now->ready ? 1 : now->failed ? 2 : 3;
    if (state_changed(state)) {
      badge_show(ui.detail[kStatusBadge],
                 now->ready    ? LV_SYMBOL_OK
                 : now->failed ? LV_SYMBOL_WARNING
                               : LV_SYMBOL_REFRESH,
                 now->ready    ? kGreen
                 : now->failed ? kRed
                               : kBlue);
    }
    fit_line(ui.detail[kStatusHeading], now->status, kSize14);
    fit_block(ui.detail[kStatusGuidance], now->guidance, 30, kSize12);
    fit_line(ui.detail[kStatusFolder], now->root, kSize14);
    fit_line(ui.detail[kStatusChanges],
             now->battery_locked      ? "Locked: low battery"
             : now->always_writable   ? "Always allowed"
             : now->writes_allowed    ? "Allowed"
             : now->writes_configured ? "Protected"
                                      : "Read only",
             kSize14);
    tint(ui.detail[kStatusChanges],
         now->battery_locked                           ? kRed
         : now->always_writable || now->writes_allowed ? kGreen
                                                       : kInk);
    unsigned count = now->client_count;
    if (count > APP_UI_MAX_CLIENTS) {
      count = APP_UI_MAX_CLIENTS;
    }
    unsigned busy = 0;
    for (unsigned index = 0; index < count; ++index) {
      busy += now->clients[index].transferring;
    }
    unsigned limit =
        ui.settings.available ? (unsigned)ui.settings.values.max_sessions : 0;
    int used = limit ? snprintf(text, sizeof(text), "%u of %u", count, limit)
                     : snprintf(text, sizeof(text), "%u open", count);
    if (busy && used > 0 && (size_t)used < sizeof(text)) {
      snprintf(text + used, sizeof(text) - (size_t)used, ", %u busy", busy);
    }
    fit_line(ui.detail[kStatusClients], text, kSize14);
    if (ui.system.storage_total_valid && ui.system.storage_used_valid &&
        ui.system.storage_used_bytes <= ui.system.storage_total_bytes) {
      char amount[32];
      ui_format_amount(
          amount,
          sizeof(amount),
          ui.system.storage_total_bytes - ui.system.storage_used_bytes);
      snprintf(text, sizeof(text), "%s free", amount);
    } else {
      snprintf(text, sizeof(text), "Checking...");
    }
    fit_line(ui.detail[kStatusCard], text, kSize14);
  } else if (ui.server_page == kServerNetwork) {
    bool selected = now->network[0] != 0;
    fit_line(ui.detail[kNetworkName],
             selected ? now->network : "Not selected",
             kSize16);
    tint(ui.detail[kNetworkName], selected ? kInk : kMuted);
    fit_line(ui.detail[kNetworkAddress],
             now->ready ? now->address : "Not connected",
             kSize16);
    tint(ui.detail[kNetworkAddress], now->ready ? kInk : kMuted);
    snprintf(text, sizeof(text), "%u", now->port);
    fit_line(ui.detail[kNetworkPort], text, kSize16);
    bool announced = now->hostname[0] != 0;
    fit_line(ui.detail[kNetworkHost],
             announced ? now->hostname : "Not announced",
             kSize16);
    tint(ui.detail[kNetworkHost], announced ? kInk : kMuted);
    bool measured =
        ui.system.wifi == APP_UI_WIFI_CONNECTED && ui.system.signal_valid;
    if (measured) {
      snprintf(text, sizeof(text), "%d dBm", ui.system.signal_dbm);
    } else {
      snprintf(text, sizeof(text), "Unknown");
    }
    fit_line(ui.detail[kNetworkSignal], text, kSize16);
    // The same thresholds as the header's signal bars.
    tint(ui.detail[kNetworkSignal],
         !measured                     ? kMuted
         : ui.system.signal_dbm >= -67 ? kGreen
         : ui.system.signal_dbm >= -75 ? kAmber
                                       : kRed);
  } else {
    fit_line(ui.detail[kAboutVersion], FIRMFTP_VERSION, kSize16);
    fit_line(ui.detail[kAboutBuild], now->build, kSize16);
    fit_line(ui.detail[kAboutStage], now->stage, kSize16);
    snprintf(text, sizeof(text), "%lu", (unsigned long)now->stage_result);
    fit_line(ui.detail[kAboutResult], text, kSize16);
    fit_line(ui.detail[kAboutRadio], now->radio, kSize16);
    fit_line(ui.detail[kAboutLast], now->last_step, kSize16);
  }
}

// Replace the page area only. The page switches stay in place, so this is
// safe while one of them is still dispatching its click.
static void server_show(unsigned page) {
  ui.server_page = page < kServerPages ? page : kServerStatus;
  lv_obj_t *area = ui.dialog_viewport;
  lv_obj_clean(area);
  memset(ui.detail, 0, sizeof(ui.detail));
  ui.detail_state = UINT32_MAX;
  if (ui.server_page == kServerStatus) {
    lv_obj_t *status = panel(area, 12, 2, 280, 56);
    ui.detail[kStatusBadge] = badge(status, 8, 8);
    ui.detail[kStatusHeading] =
        ui_label(status, 40, 4, 232, &lv_font_montserrat_14, "", false);
    ui.detail[kStatusGuidance] = note(status, 40, 22, 232, kSize12, true);
    ui.detail[kStatusFolder] = tile(area, 12, 62, 138, 38, "Shared folder");
    ui.detail[kStatusChanges] = tile(area, 154, 62, 138, 38, "File changes");
    ui.detail[kStatusClients] = tile(area, 12, 104, 138, 38, "Connections");
    ui.detail[kStatusCard] = tile(area, 154, 104, 138, 38, "SD card");
  } else if (ui.server_page == kServerNetwork) {
    ui.detail[kNetworkName] = tile(area, 12, 2, 280, 44, "Wi-Fi network");
    ui.detail[kNetworkAddress] = tile(area, 12, 50, 188, 44, "Address");
    ui.detail[kNetworkPort] = tile(area, 204, 50, 88, 44, "Port");
    ui.detail[kNetworkHost] = tile(area, 12, 98, 178, 44, "Hostname");
    ui.detail[kNetworkSignal] = tile(area, 194, 98, 98, 44, "Signal");
  } else {
    ui.detail[kAboutVersion] = tile(area, 12, 2, 92, 44, "Version");
    ui.detail[kAboutBuild] = tile(area, 108, 2, 184, 44, "Build");
    ui.detail[kAboutStage] = tile(area, 12, 50, 188, 44, "Stage");
    ui.detail[kAboutResult] = tile(area, 204, 50, 88, 44, "Result");
    ui.detail[kAboutRadio] = tile(area, 12, 98, 138, 44, "Radio");
    ui.detail[kAboutLast] = tile(area, 154, 98, 138, 44, "Last step");
  }
  for (unsigned index = 0; index < kServerPages; ++index) {
    if (index == ui.server_page) {
      lv_obj_add_state(ui.segments[index], LV_STATE_CHECKED);
    } else {
      lv_obj_remove_state(ui.segments[index], LV_STATE_CHECKED);
    }
  }
  server_present();
}

void ui_server_open(void) {
  lv_obj_t *card = open_card(DIALOG_SERVER, "Server details");
  ui.dialog_viewport = ui_area(card, 0, 36, 304, 144, false);
  ui.dialog_buttons[0] = ui_button(card, "Close", 8, 184, 62, 32, CLOSE_DIALOG);
  ui.dialog_count = 1;
  // The page switches echo the main tab bar: one track, the open page filled.
  lv_obj_t *track = ui_area(card, 76, 184, 220, 32, true);
  lv_obj_set_style_radius(track, 16, 0);
  lv_obj_set_style_bg_color(track, lv_color_hex(0xdce7ee), 0);
  lv_obj_set_style_border_color(track, lv_color_hex(0xc4d5e0), 0);
  static const char *const names[kServerPages] = {"Status", "Network", "About"};
  for (unsigned index = 0; index < kServerPages; ++index) {
    lv_obj_t *page = ui_button(
        card, names[index], 78 + index * 72, 186, 72, 28, SERVER_PAGE + index);
    lv_obj_set_style_radius(page, 14, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_shadow_width(page, 0, 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_font(page, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(page, lv_color_hex(0x405b6c), 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(page, lv_color_hex(0x178fc5), LV_STATE_CHECKED);
    lv_obj_set_style_bg_grad_dir(page, LV_GRAD_DIR_NONE, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(page, lv_color_hex(0xffffff), LV_STATE_CHECKED);
    ui.segments[index] = page;
  }
  server_show(kServerStatus);
  ui_refresh_focus();
}

// ---------------------------------------------------------------- Update

enum {
  kUpdateInstalled,
  kUpdateLatest,
  kUpdateArrow,
  kUpdateBadge,
  kUpdateHeading,
  kUpdateMessage,
  kUpdateProgress
};

void ui_update_open(void) {
  lv_obj_t *card = open_card(DIALOG_UPDATE, "Software update");
  ui.detail[kUpdateInstalled] = tile(card, 12, 38, 124, 44, "Installed");
  fit_line(ui.detail[kUpdateInstalled], FIRMFTP_VERSION, kSize16);
  ui.detail[kUpdateArrow] = ui_label(
      card, 136, 52, 32, &lv_font_montserrat_14, LV_SYMBOL_RIGHT, false);
  lv_obj_set_style_text_align(ui.detail[kUpdateArrow], LV_TEXT_ALIGN_CENTER, 0);
  ui.detail[kUpdateLatest] = tile(card, 168, 38, 124, 44, "Latest");
  lv_obj_t *status = panel(card, 12, 86, 280, 92);
  ui.detail[kUpdateBadge] = badge(status, 8, 7);
  ui.update_spinner = ui_spinner(status, 10, 9, 20);
  ui.detail[kUpdateHeading] =
      ui_label(status, 40, 10, 230, &lv_font_montserrat_14, "", false);
  ui.detail[kUpdateMessage] =
      ui_label(status, 10, 32, 260, &lv_font_montserrat_12, "", true);
  lv_obj_set_style_text_line_space(ui.detail[kUpdateMessage], kLineSpace, 0);
  ui.update_bar = ui_progress_bar(status, 10, 68, 260, 6);
  ui.detail[kUpdateProgress] = note(status, 10, 76, 260, kSize10, false);
  ui.dialog_buttons[0] =
      ui_button(card, "Close", 8, 184, 134, 32, CLOSE_DIALOG);
  ui.dialog_buttons[1] =
      ui_button(card, "Check again", 150, 184, 146, 32, UPDATE_ACTION);
  ui.dialog_count = 2;
  ui_details_present();
  ui_refresh_focus();
}

static void update_present(void) {
  static const struct {
    const char *heading, *symbol;
    uint32_t color;
  } looks[] = {
      [APP_UI_UPDATE_IDLE] = {"Ready to check", LV_SYMBOL_REFRESH, kMuted},
      [APP_UI_UPDATE_CHECKING] = {"Checking", LV_SYMBOL_REFRESH, kBlue},
      [APP_UI_UPDATE_AVAILABLE] = {"Update available",
                                   LV_SYMBOL_DOWNLOAD,
                                   kBlue},
      [APP_UI_UPDATE_CURRENT] = {"Up to date", LV_SYMBOL_OK, kGreen},
      [APP_UI_UPDATE_DOWNLOADING] = {"Downloading", LV_SYMBOL_DOWNLOAD, kBlue},
      [APP_UI_UPDATE_INSTALLING] = {"Installing", LV_SYMBOL_DOWNLOAD, kBlue},
      [APP_UI_UPDATE_INSTALLED] = {"Update installed", LV_SYMBOL_OK, kGreen},
      [APP_UI_UPDATE_FAILED] = {"Update failed", LV_SYMBOL_WARNING, kRed},
      [APP_UI_UPDATE_CANCELLED] = {"Cancelled", LV_SYMBOL_CLOSE, kMuted},
  };
  const AppUiSnapshot *now = &ui.snapshot;
  unsigned phase = now->update_phase;
  if (phase >= sizeof(looks) / sizeof(looks[0])) {
    phase = APP_UI_UPDATE_IDLE;
  }
  lv_obj_set_hidden(ui.update_spinner, !now->update_busy);
  lv_obj_set_hidden(ui.detail[kUpdateBadge], now->update_busy);
  if (state_changed(phase)) {
    badge_show(
        ui.detail[kUpdateBadge], looks[phase].symbol, looks[phase].color);
    ui_set_text(ui.detail[kUpdateHeading], looks[phase].heading);
    tint(ui.detail[kUpdateHeading],
         looks[phase].color == kMuted ? kInk : looks[phase].color);
  }
  bool offered = phase == APP_UI_UPDATE_AVAILABLE ||
                 phase == APP_UI_UPDATE_DOWNLOADING ||
                 phase == APP_UI_UPDATE_INSTALLING;
  bool known = now->update_version[0] != 0;
  fit_line(ui.detail[kUpdateLatest],
           known                             ? now->update_version
           : phase == APP_UI_UPDATE_CHECKING ? "Checking..."
                                             : "Not checked",
           kSize16);
  tint(ui.detail[kUpdateLatest],
       !known    ? kMuted
       : offered ? kBlue
       : phase == APP_UI_UPDATE_CURRENT || phase == APP_UI_UPDATE_INSTALLED
           ? kGreen
           : kInk);
  tint(ui.detail[kUpdateArrow], known && offered ? kBlue : kMuted);

  // The progress row appears only while a download is running.
  bool downloading = now->update_total_bytes != 0;
  lv_obj_set_hidden(ui.update_bar, !downloading);
  lv_obj_set_hidden(ui.detail[kUpdateProgress], !downloading);
  if (downloading) {
    uint64_t percent =
        (uint64_t)now->update_received_bytes * 100 / now->update_total_bytes;
    if (percent > 100) {
      percent = 100;
    }
    lv_bar_set_value(ui.update_bar, (int32_t)percent, LV_ANIM_OFF);
    char text[96], received[32], total[32];
    ui_format_amount(received, sizeof(received), now->update_received_bytes);
    ui_format_amount(total, sizeof(total), now->update_total_bytes);
    snprintf(text,
             sizeof(text),
             "%u%%   %s of %s",
             (unsigned)percent,
             received,
             total);
    ui_set_text(ui.detail[kUpdateProgress], text);
  }
  const char *message = now->update_status;
  if (!message[0]) {
    message = now->ready ? "Choose Check again to look for a new version."
                         : "Connect to Wi-Fi to check for updates.";
  }
  // Long transport errors shrink to fit the room the progress row leaves.
  fit_block(ui.detail[kUpdateMessage], message, downloading ? 34 : 56, kSize12);
  ui_button_text(ui.dialog_buttons[1],
                 now->update_install_available
                     ? (now->update_path[0] ? "Install update" : "Download")
                     : "Check again");
  ui_enabled(ui.dialog_buttons[1],
             now->update_install_available || now->update_check_available);
}

// ---------------------------------------------------------------- Time

// Slots: one name, host and mark per source, then the shared lines.
enum {
  kTimeName,
  kTimeHost,
  kTimeMark,
  kTimePerSource
};
enum {
  kTimeIntro = kTimePerSource * APP_UI_TIME_SOURCES,
  kTimeStatus,
  kTimeSlots
};
_Static_assert(kTimeSlots <= sizeof(ui.detail) / sizeof(ui.detail[0]),
               "Time dialog needs a slot for every line");

void ui_time_open(void) {
  lv_obj_t *card = open_card(DIALOG_TIME, "Sync time");
  ui.detail[kTimeIntro] = note(card, 12, 36, 280, kSize12, true);
  for (unsigned source = 0; source < APP_UI_TIME_SOURCES; ++source) {
    lv_obj_t *choice = ui_button(
        card, "", 12, 72 + (int)source * 44, 280, 40, TIME_SOURCE + source);
    lv_obj_t **slot = &ui.detail[source * kTimePerSource];
    slot[kTimeName] = lv_obj_get_child(choice, 0);
    lv_obj_align(slot[kTimeName], LV_ALIGN_TOP_LEFT, 12, 4);
    slot[kTimeHost] = note(choice, 12, 22, 220, kSize10, false);
    slot[kTimeMark] = ui_label(
        choice, 250, 11, 20, &lv_font_montserrat_14, LV_SYMBOL_RIGHT, false);
    lv_obj_set_style_text_align(slot[kTimeMark], LV_TEXT_ALIGN_RIGHT, 0);
    ui.dialog_buttons[source] = choice;
  }
  ui.dialog_spinner = ui_spinner(card, 12, 163, 14);
  ui.detail[kTimeStatus] =
      ui_label(card, 12, 162, 280, &lv_font_montserrat_12, "", false);
  ui.dialog_buttons[APP_UI_TIME_SOURCES] =
      ui_button(card, "Close", 8, 184, 288, 32, CLOSE_DIALOG);
  ui.dialog_count = APP_UI_TIME_SOURCES + 1;
  // Start on the service used last, which is the first one before any sync.
  ui.dialog_focus = ui.time_choice < APP_UI_TIME_SOURCES ? ui.time_choice : 0;
  ui_details_present();
  ui_refresh_focus();
}

static void time_present(void) {
  const AppUiSnapshot *now = &ui.snapshot;
  unsigned latest =
      now->time_source < APP_UI_TIME_SOURCES ? now->time_source : 0;
  bool busy = now->time_phase == APP_UI_TIME_BUSY;
  bool any = false;
  for (unsigned source = 0; source < APP_UI_TIME_SOURCES; ++source) {
    const AppUiTimeSource *choice = &now->time_sources[source];
    lv_obj_t **slot = &ui.detail[source * kTimePerSource];
    ui_set_text(slot[kTimeName], choice->name);
    ui_set_text(slot[kTimeHost], choice->host);
    bool synced = now->time_phase == APP_UI_TIME_SYNCED && source == latest;
    ui_set_text(slot[kTimeMark], synced ? LV_SYMBOL_OK : LV_SYMBOL_RIGHT);
    tint(slot[kTimeMark], synced ? kGreen : kMuted);
    ui_enabled(ui.dialog_buttons[source], choice->available);
    any = any || choice->available;
  }
  // A disabled choice cannot keep the focus the controller acts on.
  if (ui.dialog_focus < APP_UI_TIME_SOURCES &&
      !now->time_sources[ui.dialog_focus].available) {
    unsigned other = (ui.dialog_focus + 1) % APP_UI_TIME_SOURCES;
    ui.dialog_focus =
        now->time_sources[other].available ? other : APP_UI_TIME_SOURCES;
  }
  ui_set_text(ui.detail[kTimeIntro],
              !now->ready ? "Connect to Wi-Fi to sync the clock."
              : busy || any
                  ? "Set the clock from an internet time server. Your time "
                    "zone stays as it is."
                  : "Time servers ask clients to wait between requests. Try "
                    "again in a minute.");
  char text[128];
  const char *name = now->time_sources[latest].name;
  uint32_t color = kMuted;
  if (now->time_phase == APP_UI_TIME_SYNCED) {
    snprintf(text, sizeof(text), "Clock synced using %s", name);
    color = kGreen;
  } else if (now->time_phase == APP_UI_TIME_IDLE || !now->time_sync_status[0]) {
    snprintf(text, sizeof(text), "%s", now->ready ? "Choose a server." : "");
  } else {
    snprintf(text, sizeof(text), "%s: %s", name, now->time_sync_status);
    color = busy ? kInk : kRed;
  }
  lv_obj_set_hidden(ui.dialog_spinner, !busy);
  lv_obj_set_x(ui.detail[kTimeStatus], busy ? 32 : 12);
  lv_obj_set_width(ui.detail[kTimeStatus], busy ? 260 : 280);
  ui_set_text(ui.detail[kTimeStatus], text);
  tint(ui.detail[kTimeStatus], color);
}

// ---------------------------------------------------------------- Shared

void ui_details_present(void) {
  switch (ui.dialog) {
    case DIALOG_LOGIN:
    case DIALOG_PASSWORD:
      login_present();
      break;
    case DIALOG_SERVER:
      server_present();
      break;
    case DIALOG_UPDATE:
      update_present();
      break;
    case DIALOG_TIME:
      time_present();
      break;
    default:
      break;
  }
}

// Drain the reveal countdown. The owner closes the dialog at zero.
void ui_details_tick(void) {
  if (ui.dialog != DIALOG_PASSWORD || !ui.dialog_bar) {
    return;
  }
  uint32_t elapsed = ui.now - ui.revealed;
  uint32_t total = kRevealSeconds * 1000u;
  int32_t left =
      elapsed >= total ? 0 : (int32_t)((total - elapsed + 999) / 1000);
  if (lv_bar_get_value(ui.dialog_bar) == left &&
      lv_label_get_text(ui.detail[kLoginNote])[0]) {
    return;
  }
  lv_bar_set_value(ui.dialog_bar, left, LV_ANIM_OFF);
  char text[40];
  snprintf(text,
           sizeof(text),
           "Hidden in %d second%s",
           (int)left,
           left == 1 ? "" : "s");
  ui_set_text(ui.detail[kLoginNote], text);
}

void ui_details_poll(uint32_t down) {
  if (ui.dialog != DIALOG_SERVER) {
    return;
  }
  if ((down & KEY_LEFT) && ui.server_page > 0) {
    server_show(ui.server_page - 1);
  } else if ((down & KEY_RIGHT) && ui.server_page + 1 < kServerPages) {
    server_show(ui.server_page + 1);
  }
}

bool ui_details_activate(unsigned action) {
  if (ui.dialog == DIALOG_SERVER && action >= SERVER_PAGE &&
      action < SERVER_PAGE + kServerPages) {
    server_show(action - SERVER_PAGE);
    return true;
  }
  if (ui.dialog == DIALOG_TIME && action >= TIME_SOURCE &&
      action < TIME_SOURCE + APP_UI_TIME_SOURCES) {
    ui.time_choice = action - TIME_SOURCE;
    ui.action = APP_UI_SYNC_TIME;
    return true;
  }
  return false;
}
