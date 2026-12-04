/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui.h"
#include "ftp_memory.h"
#include "lvgl.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* Native HID bits, also used by the portable input/render harness. */
enum {
  KEY_CONFIRM = 1,
  KEY_BACK = 2,
  KEY_FOCUS = 4,
  KEY_SHUTDOWN = 8,
  KEY_RIGHT = 16,
  KEY_LEFT = 32,
  KEY_UP = 64,
  KEY_DOWN = 128,
  KEY_NEXT_TAB = 256,
  KEY_PREVIOUS_TAB = 512
};
typedef enum {
  PAGE_CONNECT,
  PAGE_TRANSFERS,
  PAGE_SERVER,
  PAGE_COUNT
} UiPage;
typedef enum {
  DIALOG_NONE,
  DIALOG_CONNECTION,
  DIALOG_SERVER,
  DIALOG_PASSWORD
} UiDialog;
enum {
  OPEN_CONNECTION = 100,
  OPEN_SERVER,
  CLOSE_DIALOG
};

static FTP_WORK struct {
  lv_obj_t *screen, *content, *badge, *tabs[PAGE_COUNT];
  lv_obj_t *caption, *address, *port, *hostname, *network, *username, *status,
      *permissions;
  lv_obj_t *viewport, *body, *buttons[4];
  lv_obj_t *overlay, *dialog_viewport, *dialog_body, *dialog_buttons[2];
  unsigned button_count, focus[PAGE_COUNT], dialog_count, dialog_focus;
  UiPage page;
  UiDialog dialog;
  AppUiFlush flush;
  AppUiAction action;
  AppUiSnapshot snapshot;
  char secret[65];
  uint32_t now, rendered, revealed, repeat_at, repeat_key;
  bool initialized, logs, touching;
  unsigned touch_x, touch_y;
} ui;

static void present_page(void);
static void present_dialog(void);
static void refresh_focus(void);
static void clicked(lv_event_t *event);

static void erase_secret(void) {
  volatile char *byte = ui.secret;
  for (size_t i = 0; i < sizeof(ui.secret); ++i) {
    byte[i] = 0;
  }
}
static void close_dialog(void) {
  if (ui.overlay) {
    lv_obj_delete(ui.overlay);
  }
  ui.overlay = ui.dialog_body = ui.dialog_viewport = NULL;
  ui.dialog = DIALOG_NONE;
  ui.dialog_count = 0;
  erase_secret();
  refresh_focus();
}
static void flush_pixels(lv_display_t *display,
                         const lv_area_t *area,
                         uint8_t *pixels) {
  ui.flush(area->x1,
           area->y1,
           area->x2 - area->x1 + 1,
           area->y2 - area->y1 + 1,
           (const uint16_t *)pixels);
  lv_display_flush_ready(display);
}
static void touch_read(lv_indev_t *input, lv_indev_data_t *data) {
  (void)input;
  data->point.x = ui.touch_x;
  data->point.y = ui.touch_y;
  data->state = ui.touching ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static lv_obj_t *area(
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
static lv_obj_t *label(lv_obj_t *parent,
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
static void set_text(lv_obj_t *object, const char *text) {
  if (object && strcmp(lv_label_get_text(object), text)) {
    lv_label_set_text(object, text);
  }
}
static void enabled(lv_obj_t *object, bool value) {
  if (value) {
    lv_obj_remove_state(object, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(object, LV_STATE_DISABLED);
  }
}
static lv_obj_t *button(lv_obj_t *parent,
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
      object, clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)action);
  return object;
}
static void page_button(const char *text, int x, int y, unsigned action) {
  ui.buttons[ui.button_count++] = button(
      ui.content, text, x, y, 148, ui.page == PAGE_CONNECT ? 34 : 40, action);
}
static void button_text(lv_obj_t *object, const char *text) {
  lv_obj_t *caption = lv_obj_get_child(object, 0);
  set_text(caption, text);
  lv_obj_center(caption);
}
static void refresh_focus(void) {
  if (ui.button_count) {
    unsigned *focus = &ui.focus[ui.page];
    *focus %= ui.button_count;
    for (unsigned attempt = 0; attempt < ui.button_count; ++attempt) {
      if (!lv_obj_has_state(ui.buttons[*focus], LV_STATE_DISABLED)) {
        break;
      }
      *focus = (*focus + 1) % ui.button_count;
    }
    for (unsigned i = 0; i < ui.button_count; ++i) {
      if (!ui.logs && ui.dialog == DIALOG_NONE && i == *focus) {
        lv_obj_add_state(ui.buttons[i], LV_STATE_FOCUSED);
      } else {
        lv_obj_remove_state(ui.buttons[i], LV_STATE_FOCUSED);
      }
    }
  }
  for (unsigned i = 0; i < ui.dialog_count; ++i) {
    if (i == ui.dialog_focus) {
      lv_obj_add_state(ui.dialog_buttons[i], LV_STATE_FOCUSED);
    } else {
      lv_obj_remove_state(ui.dialog_buttons[i], LV_STATE_FOCUSED);
    }
  }
}
static void open_dialog(UiDialog dialog) {
  close_dialog();
  ui.dialog = dialog;
  ui.dialog_focus = 0;
  /* A full-screen input shield keeps taps from reaching the page below. */
  ui.overlay = area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_color(ui.overlay, lv_color_hex(0x254457), 0);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_40, 0);
  lv_obj_t *card = area(ui.overlay, 8, 8, 304, 224, true);
  const char *title = dialog == DIALOG_CONNECTION ? "Connection details"
                      : dialog == DIALOG_SERVER   ? "Server details"
                                                  : "FTP password";
  label(card, 12, 10, 280, &lv_font_montserrat_20, title, false);
  ui.dialog_viewport = area(card, 12, 44, 280, 116, false);
  lv_obj_set_scrollable(ui.dialog_viewport, true);
  lv_obj_set_scroll_dir(ui.dialog_viewport, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(ui.dialog_viewport, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_width(ui.dialog_viewport, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(ui.dialog_viewport, LV_OPA_60, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(
      ui.dialog_viewport, lv_color_hex(0x6d9bb4), LV_PART_SCROLLBAR);
  lv_obj_t *hint =
      label(card,
            12,
            164,
            280,
            &lv_font_montserrat_14,
            dialog == DIALOG_PASSWORD ? "Hidden after 30 seconds"
                                      : "Up/Down: Scroll / B: Back",
            false);
  lv_obj_set_style_text_color(hint, lv_color_hex(0x597383), 0);
  ui.dialog_body =
      label(ui.dialog_viewport, 0, 0, 268, &lv_font_montserrat_14, "", true);
  lv_obj_set_style_text_line_space(ui.dialog_body, 4, 0);
  ui.dialog_buttons[0] = button(card,
                                "Close",
                                8,
                                184,
                                dialog == DIALOG_CONNECTION ? 134 : 288,
                                32,
                                CLOSE_DIALOG);
  ui.dialog_count = 1;
  if (dialog == DIALOG_CONNECTION) {
    ui.dialog_buttons[1] =
        button(card, "Show password", 150, 184, 146, 32, APP_UI_REVEAL);
    ui.dialog_count = 2;
  }
  present_dialog();
  refresh_focus();
}
static void present_dialog(void) {
  if (ui.dialog == DIALOG_NONE || ui.dialog == DIALOG_PASSWORD) {
    return;
  }
  static FTP_WORK char details[1200];
  if (ui.dialog == DIALOG_CONNECTION) {
    snprintf(details,
             sizeof(details),
             "%s\n%s\n\nAddress: %s\nPort: %u\nName: %s\nUsername: %s\n"
             "Wi-Fi: %s\nFolder: %s\n\n%s",
             ui.snapshot.status,
             ui.snapshot.guidance,
             ui.snapshot.ready ? ui.snapshot.address : "Not connected",
             ui.snapshot.port,
             ui.snapshot.hostname[0] ? ui.snapshot.hostname : "Unavailable",
             ui.snapshot.username[0] ? ui.snapshot.username : "Not configured",
             ui.snapshot.network,
             ui.snapshot.root,
             ui.snapshot.writes_allowed ? "File changes are allowed."
             : ui.snapshot.writes_configured
                 ? "File changes need local unlock."
                 : "File changes are disabled in settings.");
    enabled(ui.dialog_buttons[1], ui.snapshot.ready);
    if (!ui.snapshot.ready) {
      ui.dialog_focus = 0;
    }
  } else {
    snprintf(details,
             sizeof(details),
             "Folder: %s\n\n%s\n%s\n\n%s",
             ui.snapshot.root,
             ui.snapshot.status,
             ui.snapshot.guidance,
             ui.snapshot.details);
  }
  set_text(ui.dialog_body, details);
}
static void build_page(void) {
  close_dialog();
  lv_obj_clean(ui.content);
  ui.button_count = 0;
  ui.caption = ui.address = ui.port = ui.hostname = ui.network = ui.username =
      NULL;
  ui.status = ui.permissions = ui.viewport = ui.body = NULL;
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    bool selected = page == ui.page;
    lv_obj_set_style_bg_color(
        ui.tabs[page], lv_color_hex(selected ? 0x178fc5 : 0xf8fbfd), 0);
    lv_obj_set_style_bg_grad_dir(ui.tabs[page], LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_bg_opa(
        ui.tabs[page], selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(
        ui.tabs[page], lv_color_hex(selected ? 0xffffff : 0x405b6c), 0);
  }
  if (ui.page == PAGE_CONNECT) {
    lv_obj_t *card = area(ui.content, 8, 4, 304, 126, true);
    ui.caption = label(
        card, 12, 8, 280, &lv_font_montserrat_14, "Connect using FTP", false);
    lv_obj_set_style_text_color(ui.caption, lv_color_hex(0x597383), 0);
    ui.address = label(card, 12, 29, 188, &lv_font_montserrat_20, "", false);
    ui.port = label(card, 202, 35, 90, &lv_font_montserrat_14, "", false);
    ui.hostname = label(card, 12, 57, 280, &lv_font_montserrat_14, "", false);
    ui.network = label(card, 12, 78, 280, &lv_font_montserrat_14, "", false);
    ui.username = label(card, 12, 100, 280, &lv_font_montserrat_14, "", false);
    page_button("Login details", 8, 136, OPEN_CONNECTION);
    page_button("Allow changes", 164, 136, APP_UI_UNLOCK);
  } else if (ui.page == PAGE_TRANSFERS) {
    lv_obj_t *card = area(ui.content, 8, 4, 304, 162, true);
    label(card, 12, 10, 280, &lv_font_montserrat_16, "File transfers", false);
    ui.viewport = area(card, 12, 36, 280, 114, false);
    lv_obj_set_scrollable(ui.viewport, true);
    lv_obj_set_scroll_dir(ui.viewport, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(ui.viewport, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(ui.viewport, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(ui.viewport, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(
        ui.viewport, lv_color_hex(0x6d9bb4), LV_PART_SCROLLBAR);
    ui.body = label(ui.viewport, 0, 0, 268, &lv_font_montserrat_14, "", true);
    lv_obj_set_style_text_line_space(ui.body, 4, 0);
  } else {
    lv_obj_t *card = area(ui.content, 8, 4, 304, 56, true);
    ui.status = label(card, 12, 8, 280, &lv_font_montserrat_16, "", false);
    ui.permissions =
        label(card, 12, 30, 280, &lv_font_montserrat_14, "", false);
    page_button("Server details", 8, 70, OPEN_SERVER);
    page_button("Diagnostics", 164, 70, APP_UI_DIAGNOSTICS);
    page_button("Power off", 164, 122, APP_UI_SHUTDOWN);
    lv_obj_set_style_text_color(ui.buttons[2], lv_color_hex(0x9c4545), 0);
  }
  present_page();
  refresh_focus();
}
static void clicked(lv_event_t *event) {
  lv_obj_t *target = lv_event_get_target_obj(event);
  if (lv_obj_has_state(target, LV_STATE_DISABLED)) {
    return;
  }
  unsigned action = (unsigned)(uintptr_t)lv_event_get_user_data(event);
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    if (target == ui.tabs[page]) {
      if (ui.page != page) {
        ui.page = (UiPage)page;
        build_page();
      }
      return;
    }
  }
  for (unsigned i = 0; i < ui.button_count; ++i) {
    if (target == ui.buttons[i]) {
      ui.focus[ui.page] = i;
    }
  }
  if (action == APP_UI_UNLOCK && ui.snapshot.writes_allowed) {
    action = APP_UI_LOCK;
  }
  if (action == OPEN_CONNECTION) {
    open_dialog(DIALOG_CONNECTION);
  } else if (action == OPEN_SERVER) {
    open_dialog(DIALOG_SERVER);
  } else if (action == CLOSE_DIALOG) {
    close_dialog();
  } else {
    // A later event cannot replace a queued shutdown with an unlock.
    if (ui.action != APP_UI_SHUTDOWN) {
      ui.action = (AppUiAction)action;
    }
  }
  refresh_focus();
}
static void present_page(void) {
  char text[192];
  set_text(ui.badge,
           ui.logs             ? "Log controls"
           : ui.snapshot.ready ? "Online"
                               : "Offline");
  lv_obj_set_style_text_color(ui.badge,
                              lv_color_hex(ui.logs             ? 0x087bb4
                                           : ui.snapshot.ready ? 0x267353
                                                               : 0x597383),
                              0);
  if (ui.page == PAGE_CONNECT) {
    set_text(ui.caption,
             ui.snapshot.ready ? "Connect using FTP" : "Connection status");
    lv_obj_set_width(ui.address, ui.snapshot.ready ? 188 : 280);
    lv_obj_set_style_text_font(
        ui.address,
        ui.snapshot.ready ? &lv_font_montserrat_20 : &lv_font_montserrat_16,
        0);
    set_text(ui.address,
             ui.snapshot.ready ? ui.snapshot.address : ui.snapshot.status);
    lv_obj_set_hidden(ui.port, !ui.snapshot.ready);
    lv_obj_set_height(ui.hostname, ui.snapshot.ready ? 18 : 38);
    lv_label_set_long_mode(
        ui.hostname,
        ui.snapshot.ready ? LV_LABEL_LONG_MODE_DOTS : LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_y(ui.network, ui.snapshot.ready ? 78 : 100);
    snprintf(text, sizeof(text), "Port %u", ui.snapshot.port);
    set_text(ui.port, text);
    set_text(ui.hostname,
             ui.snapshot.ready ? ui.snapshot.hostname : ui.snapshot.guidance);
    snprintf(text,
             sizeof(text),
             "Wi-Fi  %s",
             ui.snapshot.network[0] ? ui.snapshot.network : "Not selected");
    set_text(ui.network, text);
    if (ui.snapshot.ready && ui.snapshot.username[0]) {
      snprintf(text, sizeof(text), "User  %s", ui.snapshot.username);
      set_text(ui.username, text);
    } else {
      set_text(ui.username, "");
    }
    button_text(ui.buttons[1],
                ui.snapshot.writes_allowed      ? "Protect files"
                : ui.snapshot.writes_configured ? "Allow changes"
                                                : "Read only");
    enabled(ui.buttons[1], ui.snapshot.ready && ui.snapshot.writes_configured);
  } else if (ui.page == PAGE_TRANSFERS) {
    const char *activity = ui.snapshot.activity;
    set_text(ui.body,
             !activity[0] || !strcmp(activity, "Waiting for a client")
                 ? (ui.snapshot.ready ? "Connect an FTP client to this "
                                        "device.\n\nTransfers will appear here."
                                      : "The server is offline.\n\nReturn to "
                                        "Connect for status and next steps.")
                 : activity);
  } else {
    set_text(ui.status, ui.snapshot.status);
    set_text(ui.permissions,
             ui.snapshot.writes_allowed      ? "File changes are allowed"
             : ui.snapshot.writes_configured ? "Files protected until unlocked"
                                             : "Read-only access");
  }
}
bool app_ui_init(AppUiFlush flush, uint32_t (*milliseconds)(void)) {
  if (!flush || !milliseconds || ui.initialized) {
    return false;
  }
  void *buffer = malloc(320 * 24 * 2);
  if (!buffer) {
    return false;
  }
  ui.flush = flush;
  lv_init();
  lv_tick_set_cb(milliseconds);
  lv_display_t *display = lv_display_create(320, 240);
  if (!display) {
    free(buffer);
    return false;
  }
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(
      display, buffer, NULL, 320 * 24 * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, flush_pixels);
  lv_indev_t *input = lv_indev_create();
  lv_indev_set_display(input, display);
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input, touch_read);
  ui.screen = lv_screen_active();
  lv_obj_set_style_bg_color(ui.screen, lv_color_hex(0xeaf1f6), 0);
  lv_obj_set_style_bg_opa(ui.screen, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(ui.screen, lv_color_hex(0x263e50), 0);
  lv_obj_set_style_text_font(ui.screen, &lv_font_montserrat_16, 0);
  lv_obj_set_scrollable(ui.screen, false);
  label(ui.screen, 12, 5, 160, &lv_font_montserrat_16, "firmftp", false);
  ui.badge = label(ui.screen, 190, 6, 118, &lv_font_montserrat_14, "", false);
  lv_obj_set_style_text_align(ui.badge, LV_TEXT_ALIGN_RIGHT, 0);
  ui.content = area(ui.screen, 0, 28, 320, 174, false);
  // Navigation is one inset pill track, distinct from raised action buttons.
  lv_obj_t *tab_bar = area(ui.screen, 8, 202, 304, 34, false);
  lv_obj_set_style_radius(tab_bar, 17, 0);
  lv_obj_set_style_bg_color(tab_bar, lv_color_hex(0xdce7ee), 0);
  lv_obj_set_style_bg_opa(tab_bar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(tab_bar, 1, 0);
  lv_obj_set_style_border_color(tab_bar, lv_color_hex(0xc4d5e0), 0);
  const char *tabs[] = {"Connect", "Transfers", "Server"};
  for (unsigned page = 0; page < PAGE_COUNT; ++page) {
    ui.tabs[page] =
        button(tab_bar, tabs[page], 2 + page * 100, 2, 98, 28, APP_UI_NONE);
    lv_obj_set_style_radius(ui.tabs[page], 14, 0);
    lv_obj_set_style_border_width(ui.tabs[page], 0, 0);
    lv_obj_set_style_shadow_width(ui.tabs[page], 0, 0);
  }
  ui.initialized = true;
  strcpy(ui.snapshot.status, "Starting...");
  strcpy(ui.snapshot.guidance,
         "Preparing Wi-Fi and the SD card.\nSTART: Shut down");
  build_page();
  return true;
}
void app_ui_present(const AppUiSnapshot *snapshot) {
  if (!ui.initialized || !snapshot) {
    return;
  }
  if (snapshot != &ui.snapshot) {
    ui.snapshot = *snapshot;
  }
  if (!snapshot->ready && ui.dialog == DIALOG_PASSWORD) {
    close_dialog();
  }
  present_page();
  present_dialog();
  refresh_focus();
}
// Select a visible, enabled control in the requested direction. Prefer the
// same row/column, then the nearest forward control. Edges never wrap around
// to an unrelated (possibly destructive) action.
static unsigned directional_focus(lv_obj_t *const *buttons,
                                  unsigned count,
                                  unsigned current,
                                  uint32_t direction) {
  if (!count) {
    return current;
  }
  lv_obj_update_layout(ui.screen);
  lv_area_t origin;
  lv_obj_get_coords(buttons[current], &origin);
  int center_x = (origin.x1 + origin.x2) / 2;
  int center_y = (origin.y1 + origin.y2) / 2;
  unsigned best = current;
  int best_side = INT32_MAX, best_forward = INT32_MAX;
  for (unsigned candidate = 0; candidate < count; ++candidate) {
    if (candidate == current ||
        lv_obj_has_state(buttons[candidate], LV_STATE_DISABLED) ||
        lv_obj_is_hidden(buttons[candidate])) {
      continue;
    }
    lv_area_t bounds;
    lv_obj_get_coords(buttons[candidate], &bounds);
    int dx = (bounds.x1 + bounds.x2) / 2 - center_x;
    int dy = (bounds.y1 + bounds.y2) / 2 - center_y;
    bool horizontal = direction == KEY_LEFT || direction == KEY_RIGHT;
    int forward = horizontal ? dx : dy;
    if (direction == KEY_LEFT || direction == KEY_UP) {
      forward = -forward;
    }
    int side = abs(horizontal ? dy : dx);
    if (forward > 0 &&
        (side < best_side || (side == best_side && forward < best_forward))) {
      best = candidate;
      best_side = side;
      best_forward = forward;
    }
  }
  return best;
}

void app_ui_poll(uint32_t held, uint32_t down, uint32_t milliseconds) {
  if (!ui.initialized) {
    return;
  }
  ui.now = milliseconds;
  bool back = (down & KEY_BACK) != 0;
  if ((held & KEY_SHUTDOWN) || back) {
    close_dialog();
  }
  if (down & KEY_FOCUS) {
    close_dialog();
    ui.logs = !ui.logs;
    app_ui_log_focus(ui.logs);
    present_page();
    refresh_focus();
  }
  const uint32_t directions = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT;
  uint32_t direction = held & directions;
  if (!direction || (direction & (direction - 1))) {
    ui.repeat_key = 0;
    down &= ~directions;
  } else if (direction != ui.repeat_key) {
    ui.repeat_key = direction;
    ui.repeat_at = milliseconds + 400;
  } else if ((int32_t)(milliseconds - ui.repeat_at) >= 0) {
    down |= direction;
    ui.repeat_at = milliseconds + 90;
  }
  uint32_t shoulders = held & (KEY_PREVIOUS_TAB | KEY_NEXT_TAB);
  bool change_tab =
      (shoulders == KEY_PREVIOUS_TAB || shoulders == KEY_NEXT_TAB) &&
      (down & shoulders);
  if (held & KEY_SHUTDOWN) {
    // Main owns shutdown. Do not enqueue a competing UI action.
  } else if (change_tab) {
    close_dialog();
    ui.logs = false;
    app_ui_log_focus(false);
    unsigned step = shoulders == KEY_NEXT_TAB ? 1 : PAGE_COUNT - 1;
    ui.page = (UiPage)((ui.page + step) % PAGE_COUNT);
    build_page();
    ui.repeat_key = 0;
  } else if (!ui.logs && !back) {
    if (ui.dialog != DIALOG_NONE) {
      if (down & (KEY_UP | KEY_DOWN)) {
        lv_obj_scroll_by_bounded(
            ui.dialog_viewport, 0, (down & KEY_UP) ? 32 : -32, LV_ANIM_OFF);
      } else if (down & (KEY_LEFT | KEY_RIGHT)) {
        ui.dialog_focus = directional_focus(
            ui.dialog_buttons, ui.dialog_count, ui.dialog_focus, direction);
      }
      refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(
            ui.dialog_buttons[ui.dialog_focus], LV_EVENT_CLICKED, NULL);
      }
    } else if (ui.page == PAGE_TRANSFERS) {
      if (down & (KEY_UP | KEY_DOWN)) {
        lv_obj_scroll_by_bounded(
            ui.viewport, 0, (down & KEY_UP) ? 28 : -28, LV_ANIM_OFF);
      }
    } else {
      if (down & directions) {
        ui.focus[ui.page] = directional_focus(
            ui.buttons, ui.button_count, ui.focus[ui.page], direction);
      }
      refresh_focus();
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(
            ui.buttons[ui.focus[ui.page]], LV_EVENT_CLICKED, NULL);
      }
    }
  }
  if (ui.dialog == DIALOG_PASSWORD &&
      (uint32_t)(milliseconds - ui.revealed) >= 30000) {
    close_dialog();
  }
  if ((uint32_t)(milliseconds - ui.rendered) >= 33) {
    ui.rendered = milliseconds;
    lv_timer_handler();
  }
}
bool app_ui_logs_focused(void) {
  return !ui.initialized || ui.logs;
}
AppUiAction app_ui_action(void) {
  AppUiAction action = ui.action;
  ui.action = APP_UI_NONE;
  return action;
}
void app_ui_password(const char *password) {
  if (!ui.initialized || !ui.snapshot.ready || !password) {
    return;
  }
  open_dialog(DIALOG_PASSWORD);
  snprintf(ui.secret, sizeof(ui.secret), "%s", password);
  ui.revealed = ui.now;
  lv_obj_set_style_text_font(ui.dialog_body, &lv_font_montserrat_16, 0);
  lv_label_set_text_static(ui.dialog_body, ui.secret);
}
void app_ui_touch(bool pressed, unsigned x, unsigned y) {
  ui.touching = pressed;
  ui.touch_x = x > 319 ? 319 : x;
  ui.touch_y = y > 239 ? 239 : y;
  if (pressed && ui.initialized && ui.logs) {
    ui.logs = false;
    app_ui_log_focus(false);
    present_page();
    refresh_focus();
  }
}
