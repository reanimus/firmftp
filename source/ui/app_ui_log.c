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
  lv_obj_t *title, *status, *mode, *controls, *card;
  lv_obj_t *battery_icon, *battery_percent;
  lv_obj_t *battery, *clock, *wifi_disconnected, *storage, *signal_bars[4];
  lv_obj_t *rows[APP_UI_LOG_ROWS];
  lv_font_t font;
  // The chosen theme, and the states its colors depend on, so a theme change
  // can restyle the screen without waiting for the next snapshot.
  unsigned theme;
  uint8_t row_levels[APP_UI_LOG_ROWS];
  bool status_alert, focused;
} log_ui;

// One palette per on-screen log theme, in the order of the names in
// settings.c. System is this project's own; the others take their colors from
// the named projects, all published under the MIT license. See
// licenses/log-themes.txt for their notices and docs/REFERENCES.md for the
// sources. The viewer colors each row by
// its entry's level, so the four level colors must differ from one another
// and stay readable on the card.
typedef struct {
  const char *name;
  uint32_t page, card;        // Behind the header and footer; behind the log.
  uint32_t text, muted;       // Header text; hints and unknown readings.
  uint32_t accent, inactive;  // Title and lit signal bars; unlit bars.
  uint32_t alert, ok;         // Low battery and failures; charging.
  uint32_t level[4];          // Rows of ERROR, WARN, INFO and DEBUG entries.
} LogTheme;

static const LogTheme themes[SETTINGS_LOG_THEMES] = {
    {.name = "System",
     .page = 0xeef3f6,
     .card = 0xffffff,
     .text = 0x263e50,
     .muted = 0x536777,
     .accent = 0x087bb4,
     .inactive = 0xc4cfd6,
     .alert = 0xe00000,
     .ok = 0x21834a,
     // Errors are a brighter red than the bottom screen's, and debug is
     // magenta on purpose: both should stand out from the ordinary ink rather
     // than recede. Each theme has one red, shared by its header alerts.
     .level = {0xe00000, 0x9a6200, 0x263e50, 0xc000c0}},
    // Solarized by Ethan Schoonover: base3/base2 backgrounds, base01 text.
    // Warnings use orange here: yellow falls below 3:1 on the light card.
    {.name = "Solarized Light",
     .page = 0xeee8d5,
     .card = 0xfdf6e3,
     .text = 0x586e75,
     .muted = 0x657b83,
     .accent = 0x268bd2,
     .inactive = 0x93a1a1,
     .alert = 0xdc322f,
     .ok = 0x859900,
     .level = {0xdc322f, 0xcb4b16, 0x586e75, 0x6c71c4}},
    // Solarized: base03 background, base0 body text, base1 for the header.
    {.name = "Solarized Dark",
     .page = 0x002b36,
     .card = 0x002b36,
     .text = 0x93a1a1,
     .muted = 0x839496,
     .accent = 0x268bd2,
     .inactive = 0x586e75,
     .alert = 0xdc322f,
     .ok = 0x859900,
     .level = {0xdc322f, 0xb58900, 0x839496, 0x268bd2}},
    // Gruvbox by morhetz: dark0 on dark0_hard, light1 text, gray debug.
    {.name = "Gruvbox Dark",
     .page = 0x1d2021,
     .card = 0x282828,
     .text = 0xebdbb2,
     .muted = 0xa89984,
     .accent = 0xfe8019,
     .inactive = 0x504945,
     .alert = 0xfb4934,
     .ok = 0xb8bb26,
     .level = {0xfb4934, 0xfabd2f, 0xebdbb2, 0x928374}},
    // Dracula by Zeno Rocha and contributors: Background, Foreground, accents.
    {.name = "Dracula",
     .page = 0x282a36,
     .card = 0x282a36,
     .text = 0xf8f8f2,
     .muted = 0x6272a4,
     .accent = 0xff79c6,
     .inactive = 0x44475a,
     .alert = 0xff5555,
     .ok = 0x50fa7b,
     .level = {0xff5555, 0xffb86c, 0xf8f8f2, 0xbd93f9}},
    // Nord by Sven Greb: nord0 background, nord4 text, Frost and Aurora.
    {.name = "Nord",
     .page = 0x2e3440,
     .card = 0x2e3440,
     .text = 0xd8dee9,
     .muted = 0x81a1c1,
     .accent = 0x88c0d0,
     .inactive = 0x4c566a,
     .alert = 0xbf616a,
     .ok = 0xa3be8c,
     .level = {0xbf616a, 0xebcb8b, 0xd8dee9, 0x81a1c1}},
    // Catppuccin, the Mocha flavor: base card on mantle, mauve debug.
    {.name = "Catppuccin Mocha",
     .page = 0x181825,
     .card = 0x1e1e2e,
     .text = 0xcdd6f4,
     .muted = 0xa6adc8,
     .accent = 0x89b4fa,
     .inactive = 0x45475a,
     .alert = 0xf38ba8,
     .ok = 0xa6e3a1,
     .level = {0xf38ba8, 0xf9e2af, 0xcdd6f4, 0xcba6f7}},
    // Tokyo Night by Enkia, the Night variant: its editor background on its
    // sidebar background, editor foreground, magenta debug.
    {.name = "Tokyo Night",
     .page = 0x16161e,
     .card = 0x1a1b26,
     .text = 0xa9b1d6,
     .muted = 0x787c99,
     .accent = 0x7aa2f7,
     .inactive = 0x414868,
     .alert = 0xf7768e,
     .ok = 0x9ece6a,
     .level = {0xf7768e, 0xe0af68, 0xa9b1d6, 0xbb9af7}},
    // One Dark, Atom's syntax theme by GitHub. Its source gives HSL values;
    // these are their RGB equivalents: mono-1 text on syntax-bg, purple debug.
    {.name = "Atom One Dark",
     .page = 0x282c34,
     .card = 0x282c34,
     .text = 0xabb2bf,
     .muted = 0x828997,
     .accent = 0x61afef,
     .inactive = 0x5c6370,
     .alert = 0xe06c75,
     .ok = 0x98c379,
     .level = {0xe06c75, 0xe5c07b, 0xabb2bf, 0xc678dd}},
    // Rose Pine (written with an accented e by its authors; the interface
    // fonts have none): surface card on base, with love, gold and iris in the
    // error, warning and hint roles the palette gives them.
    {.name = "Rose Pine",
     .page = 0x191724,
     .card = 0x1f1d2e,
     .text = 0xe0def4,
     .muted = 0x908caa,
     .accent = 0xebbcba,
     .inactive = 0x524f67,
     .alert = 0xeb6f92,
     .ok = 0x9ccfd8,
     .level = {0xeb6f92, 0xf6c177, 0xe0def4, 0xc4a7e7}},
};

static const LogTheme *theme(void) {
  return &themes[log_ui.theme < SETTINGS_LOG_THEMES ? log_ui.theme : 0];
}

const char *ui_log_theme_name(unsigned index) {
  return index < SETTINGS_LOG_THEMES ? themes[index].name : themes[0].name;
}

static void set_text_color(lv_obj_t *object, uint32_t color) {
  lv_color_t wanted = lv_color_hex(color);
  if (!lv_color_eq(lv_obj_get_style_text_color(object, LV_PART_MAIN), wanted)) {
    lv_obj_set_style_text_color(object, wanted, 0);
  }
}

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

static void apply_theme(void);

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
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  log_ui.title =
      text(screen, 8, 3, 240, &lv_font_montserrat_16, "Activity Log");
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
    lv_obj_set_style_bg_opa(indicator, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(indicator, false);
  }
  // Overlay the connection marker without shifting the bars or nearby labels.
  log_ui.wifi_disconnected =
      text(screen, 292, 2, 15, &lv_font_montserrat_14, LV_SYMBOL_CLOSE);
  lv_obj_set_style_text_align(
      log_ui.wifi_disconnected, LV_TEXT_ALIGN_CENTER, 0);
  log_ui.storage = text(screen, 192, 6, 96, &lv_font_montserrat_10, "SD --/--");
  lv_obj_set_style_text_align(log_ui.storage, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_t *card = lv_obj_create(screen);
  lv_obj_set_pos(card, 0, 34);
  lv_obj_set_size(card, 400, 192);
  lv_obj_set_scrollable(card, false);
  lv_obj_set_style_pad_all(card, 0, 0);
  lv_obj_set_style_border_width(card, 0, 0);
  lv_obj_set_style_radius(card, 6, 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  log_ui.card = card;
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    log_ui.rows[row] =
        text(card, 2, 1 + row * 10, LOG_COLUMNS * 6, &log_ui.font, "");
    log_ui.row_levels[row] = LOG_INFO;
  }
  log_ui.controls = text(screen, 8, 228, 330, &lv_font_montserrat_10, "");
  log_ui.mode = text(screen, 344, 228, 48, &lv_font_montserrat_10, "Live");
  lv_obj_set_style_text_align(log_ui.mode, LV_TEXT_ALIGN_RIGHT, 0);
  app_ui_log_focus(false);
  apply_theme();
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

static void show_system(const AppUiSystemStatus *status) {
  const LogTheme *colors = theme();
  const char *icon = LV_SYMBOL_BATTERY_EMPTY;
  uint32_t battery_color = colors->muted;
  if (status->battery_valid && status->battery_percent <= 100) {
    unsigned percent = status->battery_percent;
    icon = percent >= 80   ? LV_SYMBOL_BATTERY_FULL
           : percent >= 60 ? LV_SYMBOL_BATTERY_3
           : percent >= 40 ? LV_SYMBOL_BATTERY_2
           : percent >= 15 ? LV_SYMBOL_BATTERY_1
                           : LV_SYMBOL_BATTERY_EMPTY;
    lv_label_set_text_fmt(log_ui.battery_percent, "%u%%", percent);
    battery_color = percent <= 10 ? colors->alert : colors->text;
  } else {
    lv_label_set_text(log_ui.battery_percent, "--%");
  }
  lv_label_set_text(log_ui.battery_icon, icon);
  // Charging changes only the icon color; keep its level silhouette and the
  // percentage's normal/low-battery/unknown styling inside one centered slot.
  set_text_color(log_ui.battery_icon,
                 status->charging ? colors->ok : battery_color);
  set_text_color(log_ui.battery_percent, battery_color);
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
    lv_obj_set_style_bg_color(
        log_ui.signal_bars[bar],
        lv_color_hex(bar < bars ? colors->accent : colors->inactive),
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

void app_ui_system_present(const AppUiSystemStatus *status) {
  if (!status) {
    return;
  }
  // Server details shows the same cached storage and signal readings, and a
  // theme change redraws the header from them.
  ui.system = *status;
  if (log_ui.display) {
    show_system(&ui.system);
  }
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
                        const LogLevel *levels,
                        size_t row_count,
                        bool history) {
  if (!log_ui.display || !status || !rows || row_count > APP_UI_LOG_ROWS) {
    return;
  }
  const LogTheme *colors = theme();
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
  log_ui.status_alert = status->file_state == LOG_DISPLAY_FILE_ERROR;
  set_text_color(log_ui.status,
                 log_ui.status_alert ? colors->alert : colors->text);
  lv_label_set_text(log_ui.mode, history ? "History" : "Live");
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    const char *value = row < row_count ? rows[row] : "";
    if (strcmp(lv_label_get_text(log_ui.rows[row]), value)) {
      lv_label_set_text(log_ui.rows[row], value);
    }
    // Every row of a wrapped entry arrives with that entry's level.
    unsigned level = row < row_count && levels ? (unsigned)levels[row] & 3u
                                               : (unsigned)LOG_INFO;
    log_ui.row_levels[row] = (uint8_t)level;
    set_text_color(log_ui.rows[row], colors->level[level]);
  }
}

// Restyle everything a theme colors, from the states remembered above.
static void apply_theme(void) {
  const LogTheme *colors = theme();
  lv_obj_t *screen = lv_display_get_screen_active(log_ui.display);
  lv_obj_set_style_bg_color(screen, lv_color_hex(colors->page), 0);
  lv_obj_set_style_text_color(screen, lv_color_hex(colors->text), 0);
  lv_obj_set_style_bg_color(log_ui.card, lv_color_hex(colors->card), 0);
  set_text_color(log_ui.title, colors->accent);
  set_text_color(log_ui.wifi_disconnected, colors->alert);
  set_text_color(log_ui.status,
                 log_ui.status_alert ? colors->alert : colors->text);
  set_text_color(log_ui.controls,
                 log_ui.focused ? colors->accent : colors->muted);
  for (unsigned row = 0; row < APP_UI_LOG_ROWS; ++row) {
    set_text_color(log_ui.rows[row],
                   colors->level[log_ui.row_levels[row] & 3u]);
  }
  // Battery and signal colors follow the latest readings.
  show_system(&ui.system);
}

void app_ui_log_theme(unsigned index) {
  if (index >= SETTINGS_LOG_THEMES) {
    index = 0;
  }
  if (log_ui.theme == index) {
    return;
  }
  log_ui.theme = index;
  if (log_ui.display) {
    apply_theme();
  }
}

void ui_log_sd_removed(void) {
  if (log_ui.display) {
    lv_label_set_text(log_ui.controls, "A: Power off");
    lv_label_set_text(log_ui.mode, "");
    lv_label_set_text(log_ui.status, "SD card removed");
    log_ui.status_alert = true;
    set_text_color(log_ui.status, theme()->alert);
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
  log_ui.focused = focused;
  set_text_color(log_ui.controls, focused ? theme()->accent : theme()->muted);
}
