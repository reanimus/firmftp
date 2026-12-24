/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include "ftp_memory.h"
#include <stdlib.h>
#include <string.h>

/* Only the visible page lives here. The native logger retains its byte ring,
 * row offsets and file writer; LVGL never borrows any of those owners. */
static FTP_WORK struct {
  AppUiFlush flush;
  lv_display_t *display;
  lv_obj_t *title, *status, *mode, *controls;
  lv_obj_t *battery_icon, *battery_percent;
  lv_obj_t *battery, *clock, *wifi_disconnected, *storage, *signal_bars[4];
  lv_obj_t *rows[APP_UI_LOG_ROWS];
  lv_font_t font;
} log_ui;

/* Reuse the process-lifetime donor bitmap without copying or modifying it.
 * One byte holds the six high bits of each glyph row. This preserves the
 * logger's existing ASCII cells and exact 66-column wrapping. */
static bool glyph_descriptor(const lv_font_t *font,
                             lv_font_glyph_dsc_t *glyph,
                             uint32_t letter,
                             uint32_t next) {
  (void)font;
  (void)next;
  if (letter < 32 || letter > 126) {
    return false;
  }
  glyph->adv_w = 6;
  glyph->box_w = 6;
  glyph->box_h = 10;
  glyph->ofs_x = glyph->ofs_y = 0;
  glyph->stride = 1;
  glyph->format = LV_FONT_GLYPH_FORMAT_A1;
  glyph->gid.index = letter;
  return true;
}

static const void *glyph_bitmap(lv_font_glyph_dsc_t *glyph,
                                lv_draw_buf_t *buffer) {
  const uint8_t *bitmap = glyph->resolved_font->dsc;
  bitmap += glyph->gid.index * 10;
  if (glyph->req_raw_bitmap) {
    return bitmap;
  }
  if (!buffer) {
    return NULL;
  }
  /* LVGL supplies an A8 scratch buffer sized for this glyph. Do not retain it
   * or share mutable scratch storage between glyph requests. */
  uint32_t stride = lv_draw_buf_width_to_stride(6, LV_COLOR_FORMAT_A8);
  for (unsigned y = 0; y < 10; ++y) {
    for (unsigned x = 0; x < 6; ++x) {
      buffer->data[y * stride + x] = (bitmap[y] & (0x80u >> x)) ? 255 : 0;
    }
  }
  lv_draw_buf_flush_cache(buffer, NULL);
  return buffer;
}

static void flush_pixels(lv_display_t *display,
                         const lv_area_t *area,
                         uint8_t *pixels) {
  log_ui.flush(area->x1,
               area->y1,
               area->x2 - area->x1 + 1,
               area->y2 - area->y1 + 1,
               (const uint16_t *)pixels);
  lv_display_flush_ready(display);
}

static lv_obj_t *text(lv_obj_t *parent,
                      int x,
                      int y,
                      int width,
                      const lv_font_t *font,
                      const char *value) {
  lv_obj_t *label = lv_label_create(parent);
  lv_obj_set_pos(label, x, y);
  lv_obj_set_size(label, width, font->line_height);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_letter_space(label, 0, 0);
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
  lv_label_set_text(label, value);
  return label;
}

static int size_status_label(lv_obj_t *label) {
  lv_point_t size;
  lv_text_get_size(&size,
                   lv_label_get_text(label),
                   lv_obj_get_style_text_font(label, 0),
                   0,
                   0,
                   LV_COORD_MAX,
                   LV_TEXT_FLAG_NONE);
  lv_obj_set_width(label, size.x);
  return size.x;
}

// Storage is right-anchored to its neighbors; only its own left edge varies.
static int place_status_label(lv_obj_t *label, int right) {
  int left = right - size_status_label(label);
  lv_obj_set_x(label, left);
  return left;
}

static void layout_status_indicators(void) {
  const int gap = 6;
  // Fixed slots fit every percentage/icon and HH:MM value in Montserrat 10.
  // Centering keeps variable-width glyphs balanced inside the slot without
  // moving Wi-Fi or storage when the clock or charging indicator changes.
  const int clock_width = 30, battery_width = 42;
  lv_obj_set_width(log_ui.clock, clock_width);
  lv_obj_set_x(log_ui.clock, 392 - clock_width);
  int left = 392 - clock_width - gap - battery_width;
  lv_obj_set_width(log_ui.battery, battery_width);
  lv_obj_set_x(log_ui.battery, left);
  int icon_width = size_status_label(log_ui.battery_icon);
  int percent_width = size_status_label(log_ui.battery_percent);
  int content_left = (battery_width - icon_width - 3 - percent_width) / 2;
  lv_obj_set_x(log_ui.battery_icon, content_left);
  lv_obj_set_x(log_ui.battery_percent, content_left + icon_width + 3);
  int wifi_left = left - gap - 15;
  lv_obj_set_x(log_ui.wifi_disconnected, wifi_left);
  for (unsigned bar = 0; bar < 4; ++bar) {
    lv_obj_set_x(log_ui.signal_bars[bar], wifi_left + bar * 4);
  }
  place_status_label(log_ui.storage, wifi_left - gap);
}

bool app_ui_log_init(AppUiFlush flush, const uint8_t *font_bitmap) {
  lv_display_t *bottom = lv_display_get_default();
  if (!bottom || log_ui.display || !flush || !font_bitmap) {
    return false;
  }
  void *buffer = malloc(400 * 24 * 2);
  if (!buffer) {
    return false;
  }
  lv_display_t *display = lv_display_create(400, 240);
  if (!display) {
    free(buffer);
    return false;
  }
  log_ui.display = display;
  log_ui.flush = flush;
  log_ui.font = (lv_font_t){.dsc = font_bitmap,
                            .get_glyph_dsc = glyph_descriptor,
                            .get_glyph_bitmap = glyph_bitmap,
                            .line_height = 10,
                            .static_bitmap = 1};
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(
      display, buffer, NULL, 400 * 24 * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, flush_pixels);
  lv_obj_t *screen = lv_display_get_screen_active(display);
  lv_obj_set_scrollable(screen, false);
  lv_obj_set_style_bg_color(screen, lv_color_hex(0xeef3f6), 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(screen, lv_color_hex(0x263e50), 0);
  log_ui.title =
      text(screen, 8, 3, 240, &lv_font_montserrat_16, "Activity Log");
  lv_obj_set_style_text_color(log_ui.title, lv_color_hex(0x087bb4), 0);
  log_ui.battery = lv_obj_create(screen);
  lv_obj_remove_style_all(log_ui.battery);
  lv_obj_set_pos(log_ui.battery, 314, 6);
  lv_obj_set_size(log_ui.battery, 42, lv_font_montserrat_10.line_height);
  lv_obj_set_scrollable(log_ui.battery, false);
  log_ui.battery_icon = text(log_ui.battery,
                             0,
                             0,
                             LV_SIZE_CONTENT,
                             &lv_font_montserrat_10,
                             LV_SYMBOL_BATTERY_EMPTY);
  log_ui.battery_percent = text(
      log_ui.battery, 0, 0, LV_SIZE_CONTENT, &lv_font_montserrat_10, "--%");
  log_ui.clock = text(screen, 364, 6, 28, &lv_font_montserrat_10, "--:--");
  lv_obj_set_style_text_align(log_ui.clock, LV_TEXT_ALIGN_CENTER, 0);
  log_ui.status =
      text(screen, 8, 22, 154, &lv_font_montserrat_10, "Starting...");
  for (unsigned bar = 0; bar < 4; ++bar) {
    lv_obj_t *indicator = lv_obj_create(screen);
    log_ui.signal_bars[bar] = indicator;
    lv_obj_set_pos(indicator, 292 + bar * 4, 15 - bar * 2);
    lv_obj_set_size(indicator, 3, 2 + bar * 2);
    lv_obj_set_style_border_width(indicator, 0, 0);
    lv_obj_set_style_radius(indicator, 0, 0);
    lv_obj_set_style_bg_color(indicator, lv_color_hex(0xc4cfd6), 0);
    lv_obj_set_style_bg_opa(indicator, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(indicator, false);
  }
  // Overlay the connection marker without shifting the bars or nearby labels.
  log_ui.wifi_disconnected =
      text(screen, 292, 2, 15, &lv_font_montserrat_14, LV_SYMBOL_CLOSE);
  lv_obj_set_style_text_align(
      log_ui.wifi_disconnected, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(
      log_ui.wifi_disconnected, lv_color_hex(0xb3261e), 0);
  log_ui.storage = text(screen, 192, 6, 96, &lv_font_montserrat_10, "SD --/--");
  lv_obj_set_style_text_align(log_ui.storage, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_t *card = lv_obj_create(screen);
  lv_obj_set_pos(card, 0, 34);
  lv_obj_set_size(card, 400, 192);
  lv_obj_set_scrollable(card, false);
  lv_obj_set_style_pad_all(card, 0, 0);
  lv_obj_set_style_border_width(card, 0, 0);
  lv_obj_set_style_radius(card, 6, 0);
  lv_obj_set_style_bg_color(card, lv_color_hex(0xffffff), 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    log_ui.rows[row] =
        text(card, 2, 1 + row * 10, LOG_COLUMNS * 6, &log_ui.font, "");
  }
  log_ui.controls = text(screen, 8, 228, 330, &lv_font_montserrat_10, "");
  log_ui.mode = text(screen, 344, 228, 48, &lv_font_montserrat_10, "Live");
  lv_obj_set_style_text_align(log_ui.mode, LV_TEXT_ALIGN_RIGHT, 0);
  app_ui_log_focus(false);
  layout_status_indicators();
  /* Touch remains bound to the bottom display, and later default-screen
   * operations must also continue to target the dashboard. */
  lv_display_set_default(bottom);
  return true;
}

static void format_capacity(char *text,
                            size_t capacity,
                            uint64_t bytes,
                            uint64_t unit) {
  lv_snprintf(text,
              capacity,
              "%llu.%u",
              (unsigned long long)(bytes / unit),
              (unsigned)((bytes % unit) * 10 / unit));
}

void app_ui_system_present(const AppUiSystemStatus *status) {
  if (!status) {
    return;
  }
  // Server details shows the same cached storage and signal readings.
  ui.system = *status;
  if (!log_ui.display) {
    return;
  }
  const char *icon = LV_SYMBOL_BATTERY_EMPTY;
  uint32_t battery_color = 0x536777;
  if (status->battery_valid && status->battery_percent <= 100) {
    unsigned percent = status->battery_percent;
    icon = percent >= 80   ? LV_SYMBOL_BATTERY_FULL
           : percent >= 60 ? LV_SYMBOL_BATTERY_3
           : percent >= 40 ? LV_SYMBOL_BATTERY_2
           : percent >= 15 ? LV_SYMBOL_BATTERY_1
                           : LV_SYMBOL_BATTERY_EMPTY;
    lv_label_set_text_fmt(log_ui.battery_percent, "%u%%", percent);
    battery_color = percent <= 10 ? 0xb3261e : 0x263e50;
  } else {
    lv_label_set_text(log_ui.battery_percent, "--%");
  }
  lv_label_set_text(log_ui.battery_icon, icon);
  // Charging changes only the icon color; keep its level silhouette and the
  // percentage's normal/low-battery/unknown styling inside one centered slot.
  lv_obj_set_style_text_color(
      log_ui.battery_icon,
      lv_color_hex(status->charging ? 0x21834a : battery_color),
      0);
  lv_obj_set_style_text_color(
      log_ui.battery_percent, lv_color_hex(battery_color), 0);
  if (status->clock_valid && status->minute_of_day < 1440) {
    lv_label_set_text_fmt(log_ui.clock,
                          "%02u:%02u",
                          (unsigned)status->minute_of_day / 60,
                          (unsigned)status->minute_of_day % 60);
  } else {
    lv_label_set_text(log_ui.clock, "--:--");
  }
  lv_obj_set_hidden(log_ui.wifi_disconnected,
                    status->wifi == APP_UI_WIFI_CONNECTED);
  unsigned bars = 0;
  if (status->wifi == APP_UI_WIFI_CONNECTED && status->signal_valid &&
      status->signal_dbm >= -127 && status->signal_dbm < 0) {
    bars = status->signal_dbm >= -55   ? 4
           : status->signal_dbm >= -67 ? 3
           : status->signal_dbm >= -75 ? 2
                                       : 1;
  }
  for (unsigned bar = 0; bar < 4; ++bar) {
    lv_obj_set_style_bg_color(log_ui.signal_bars[bar],
                              lv_color_hex(bar < bars ? 0x087bb4 : 0xc4cfd6),
                              0);
  }
  if (status->storage_total_valid && status->storage_total_bytes) {
    // Decimal card-capacity units keep one decimal place for both values,
    // including large cards, without crowding the adjacent header indicators.
    uint64_t unit = 1000000;
    const char *suffixes[] = {"MB", "GB", "TB", "PB", "EB"};
    unsigned unit_index = 0;
    while (unit_index < 4 && status->storage_total_bytes / unit >= 1000) {
      unit *= 1000;
      ++unit_index;
    }
    const char *suffix = suffixes[unit_index];
    char total[24], used[24] = "--";
    format_capacity(total, sizeof(total), status->storage_total_bytes, unit);
    if (status->storage_used_valid &&
        status->storage_used_bytes <= status->storage_total_bytes) {
      format_capacity(used, sizeof(used), status->storage_used_bytes, unit);
    }
    lv_label_set_text_fmt(log_ui.storage, "SD %s/%s %s", used, total, suffix);
  } else {
    lv_label_set_text(log_ui.storage, "SD --/--");
  }
  layout_status_indicators();
}

static const char *level_label(LogLevel level) {
  switch (level) {
    case LOG_ERROR:
      return "Error";
    case LOG_WARN:
      return "Warning";
    case LOG_INFO:
      return "Info";
    case LOG_DEBUG:
      return "Debug";
    default:
      return "Unknown";
  }
}

void app_ui_log_present(const LogDisplayStatus *status,
                        const char rows[][LOG_COLUMNS + 1],
                        size_t row_count,
                        bool history) {
  if (!log_ui.display || !status || !rows || row_count > APP_UI_LOG_ROWS) {
    return;
  }
  lv_label_set_text_fmt(
      log_ui.title, "Activity Log (%s)", level_label(status->display_level));
  const char *file_status = "Log File Disabled";
  switch (status->file_state) {
    case LOG_DISPLAY_FILE_ENABLED:
      lv_label_set_text_fmt(log_ui.status,
                            "Log File Enabled (%s)",
                            level_label(status->file_level));
      break;
    case LOG_DISPLAY_FILE_ERROR:
      file_status = "Log File Error";
      break;
    case LOG_DISPLAY_FILE_CLOSED:
      file_status = "Log File Closed";
      break;
    case LOG_DISPLAY_FILE_DISABLED:
      break;
  }
  if (status->file_state != LOG_DISPLAY_FILE_ENABLED) {
    lv_label_set_text(log_ui.status, file_status);
  }
  lv_obj_set_style_text_color(
      log_ui.status,
      lv_color_hex(status->file_state == LOG_DISPLAY_FILE_ERROR ? 0xb3261e
                                                                : 0x263e50),
      0);
  lv_label_set_text(log_ui.mode, history ? "History" : "Live");
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    const char *value = row < row_count ? rows[row] : "";
    if (strcmp(lv_label_get_text(log_ui.rows[row]), value)) {
      lv_label_set_text(log_ui.rows[row], value);
    }
  }
}

void ui_log_sd_removed(void) {
  if (log_ui.display) {
    lv_label_set_text(log_ui.controls, "A: Power off");
    lv_label_set_text(log_ui.mode, "");
    lv_label_set_text(log_ui.status, "SD card removed");
    lv_obj_set_style_text_color(log_ui.status, lv_color_hex(0xb3261e), 0);
  }
}

void app_ui_log_focus(bool focused) {
  if (!log_ui.display) {
    return;
  }
  lv_label_set_text(log_ui.controls,
                    focused
                        ? "Up/Down: Scroll / Left: Page Up / Right: Follow Live"
                        : "L/R: Tabs / D-pad + A: Navigate / SELECT: Logs");
  lv_obj_set_style_text_color(
      log_ui.controls, lv_color_hex(focused ? 0x087bb4 : 0x536777), 0);
}
