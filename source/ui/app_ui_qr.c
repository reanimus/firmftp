/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include "src/libs/qrcode/qrcodegen.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Even fully escaped 32/64-byte login fields and a maximum IPv4 endpoint
// fit version 13-L. Keep the four-module quiet zone inside the image.
enum {
  kSide = 200,
  kVersion = 13,
  kBuffer = qrcodegen_BUFFER_LEN_FOR_VERSION(kVersion)
};
typedef struct {
  uint8_t uri[kBuffer], modules[kBuffer];
  uint16_t pixels[kSide * kSide];
} QrImage;
static QrImage *visible;
static lv_image_dsc_t descriptor;

void ui_qr_release(void) {
  if (visible) {
    lv_image_cache_drop(&descriptor);
    settings_erase(visible, sizeof(*visible));
    free(visible);
    visible = NULL;
    descriptor.data = NULL;
  }
}

static size_t escape(uint8_t *out, const char *field) {
  static const char hex[] = "0123456789ABCDEF";
  size_t n = 0;
  while (*field) {
    unsigned char c = *field++;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || strchr("-._~", c)) {
      out[n++] = c;
    } else {
      out[n++] = '%';
      out[n++] = hex[c >> 4];
      out[n++] = hex[c & 15];
    }
  }
  return n;
}

static bool encode(QrImage *image, bool login) {
  uint8_t *uri = image->uri;
  memcpy(uri, "ftp://", 6);
  size_t n = 6;
  if (login) {
    n += escape(uri + n, ui.snapshot.username);
    uri[n++] = ':';
    n += escape(uri + n, ui.secret + ui.password_offset);
    uri[n++] = '@';
  }
  int tail = snprintf((char *)uri + n,
                      kBuffer - n,
                      "%s:%u/",
                      ui.snapshot.address,
                      ui.snapshot.port);
  if (tail <= 0 || (size_t)tail >= kBuffer - n ||
      !qrcodegen_encodeBinary(uri,
                              n + tail,
                              image->modules,
                              qrcodegen_Ecc_LOW,
                              1,
                              kVersion,
                              qrcodegen_Mask_AUTO,
                              true)) {
    return false;
  }
  int side = qrcodegen_getSize(image->modules);
  int scale = kSide / (side + 8);
  int border = (kSide - scale * side) / 2;
  memset(image->pixels, 0xff, sizeof(image->pixels));
  for (int y = 0; y < side * scale; ++y) {
    for (int x = 0; x < side * scale; ++x) {
      if (qrcodegen_getModule(image->modules, x / scale, y / scale)) {
        image->pixels[(y + border) * kSide + x + border] = 0;
      }
    }
  }
  return true;
}

void ui_qr_show(void) {
  bool login = ui.dialog == DIALOG_PASSWORD;
  if (!ui.snapshot.ready || (!login && ui.dialog != DIALOG_LOGIN) ||
      (login &&
       (!ui.password_offset || (uint32_t)(ui.now - ui.revealed) >= 30000))) {
    return;
  }
  // Encode directly with LVGL's bundled encoder. No widget owns a second
  // copy of the password. The reveal deadline continues while the QR is open.
  QrImage *image = malloc(sizeof(*image));
  bool ok = image && encode(image, login);
  ui_close_dialog();
  ui.dialog = DIALOG_QR;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_COVER, 0);
  if (ok) {
    settings_erase(image->uri, sizeof(image->uri));
    settings_erase(image->modules, sizeof(image->modules));
    visible = image;
    ui.qr_private = login;
    descriptor = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC,
                                             .cf = LV_COLOR_FORMAT_RGB565,
                                             .w = kSide,
                                             .h = kSide,
                                             .stride = 2 * kSide},
                                  .data_size = sizeof(image->pixels),
                                  .data = (const uint8_t *)image->pixels};
    lv_obj_t *code = lv_image_create(ui.overlay);
    lv_image_set_src(code, &descriptor);
    lv_obj_set_pos(code, 8, 20);
    ui_label(ui.overlay,
             216,
             28,
             100,
             &lv_font_montserrat_16,
             login ? "FTP login" : "FTP address",
             true);
    ui_label(ui.overlay,
             216,
             78,
             98,
             &lv_font_montserrat_14,
             login ? "Includes your password. Keep private."
                   : "Scan to get the address and port.",
             true);
  } else {
    if (image) {
      settings_erase(image, sizeof(*image));
      free(image);
    }
    ui_label(ui.overlay,
             12,
             50,
             280,
             &lv_font_montserrat_16,
             "QR code unavailable",
             false);
  }
  ui.dialog_buttons[0] =
      ui_button(ui.overlay, "Close", 216, 180, 96, 36, CLOSE_DIALOG);
  ui.dialog_focus = 0;
  ui.dialog_count = 1;
  ui_refresh_focus();
}
