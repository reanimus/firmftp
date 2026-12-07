/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include "timezone.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include "timezone_locations.inc"
#include "timezone_world.inc"

// Offline prototype: representative IANA locations, not political/timezone
// polygons. A tap proposes a named location; only Use stages that selection.
// Rendering/storage belongs to this application-context modal. No network or
// filesystem work occurs here. Keep cached pixels until the image is deleted.
enum {
  MAP_WIDTH = 288,
  MAP_HEIGHT = 144,
  MAP_ZOOM_MAX = 4
};
// Pixel coordinates are in the current zoom's world image. Panning changes
// only the viewport origin; it never changes the proposed timezone.
static struct {
  unsigned zoom;
  int left, top;
  lv_obj_t *viewport, *image;
  lv_point_t pressed, previous;
  bool touching, dragged;
} map_view;
static lv_draw_buf_t *map_pixels;
static lv_image_dsc_t map_image;
static const lv_image_dsc_t map_svg = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .w = 288, .h = 144},
    .data_size = sizeof(timezone_world_svg) - 1,
    .data = (const uint8_t *)timezone_world_svg};

void ui_zone_map_release(void) {
  if (map_pixels) {
    lv_image_cache_drop(&map_image);
    lv_draw_buf_destroy(map_pixels);
    map_pixels = NULL;
  }
}
static char folded(char c) {
  if (c >= 'A' && c <= 'Z') {
    return c + 'a' - 'A';
  }
  return c == '_' || c == '/' ? ' ' : c;
}
// Match every query word, ignoring case and IANA separators. Bounded names and
// queries make a straightforward scan cheaper than a separate search index.
static bool matches(const char *name, const char *query) {
  while (*query) {
    while (*query == ' ') {
      ++query;
    }
    const char *end = strchr(query, ' ');
    size_t length = end ? (size_t)(end - query) : strlen(query);
    if (!length) {
      break;
    }
    bool found = false;
    for (const char *at = name; *at && !found; ++at) {
      size_t i = 0;
      while (i < length && at[i] && folded(at[i]) == folded(query[i])) {
        ++i;
      }
      found = i == length;
    }
    if (!found) {
      return false;
    }
    query += length;
  }
  return true;
}
static void location_xy(unsigned i, int *x, int *y) {
  *x = (zone_locations[i].longitude + 18000) *
       (MAP_WIDTH * (int)map_view.zoom - 1) / 36000;
  *y = (9000 - zone_locations[i].latitude) *
       (MAP_HEIGHT * (int)map_view.zoom - 1) / 18000;
}
static void selected_position(void) {
  for (unsigned i = 0; i < sizeof(zone_locations) / sizeof(zone_locations[0]);
       ++i) {
    if (zone_locations[i].zone == ui.zone_selected) {
      location_xy(i, &ui.zone_x, &ui.zone_y);
      return;
    }
  }
  ui.zone_x = ui.zone_y = -1;
}
static void caption(void) {
  ui_set_text(ui.zone_caption,
              ui.zone_moving ? "D-pad: Pan / A: Choose / B: Back"
                             : timezone_name(ui.zone_selected));
  if (ui.zone_x >= 0) {
    lv_obj_set_hidden(ui.zone_marker, false);
    lv_obj_set_pos(ui.zone_marker,
                   ui.zone_x - map_view.left - 4,
                   ui.zone_y - map_view.top - 4);
  } else {
    lv_obj_set_hidden(ui.zone_marker, true);
  }
}
static void nearest(void) {
  unsigned best = UINT_MAX;
  for (unsigned i = 0; i < sizeof(zone_locations) / sizeof(zone_locations[0]);
       ++i) {
    int x, y;
    location_xy(i, &x, &y);
    int dx = x - ui.zone_x, dy = y - ui.zone_y;
    // Screen distance matches the user's visible map, with date-line wrapping.
    if (dx > MAP_WIDTH * (int)map_view.zoom / 2) {
      dx -= MAP_WIDTH * (int)map_view.zoom;
    }
    if (dx < -MAP_WIDTH * (int)map_view.zoom / 2) {
      dx += MAP_WIDTH * (int)map_view.zoom;
    }
    unsigned distance = dx * dx + dy * dy;
    if (distance < best) {
      best = distance;
      ui.zone_selected = zone_locations[i].zone;
    }
  }
  selected_position();
  caption();
}
static void pan_to(int left, int top) {
  map_view.left = LV_CLAMP(0, left, MAP_WIDTH * ((int)map_view.zoom - 1));
  map_view.top = LV_CLAMP(0, top, MAP_HEIGHT * ((int)map_view.zoom - 1));
  lv_obj_set_pos(map_view.image, -map_view.left, -map_view.top);
  caption();
}
static void center_selection(void) {
  int x = ui.zone_x >= 0 ? ui.zone_x : MAP_WIDTH * (int)map_view.zoom / 2;
  int y = ui.zone_y >= 0 ? ui.zone_y : MAP_HEIGHT * (int)map_view.zoom / 2;
  pan_to(x - MAP_WIDTH / 2, y - MAP_HEIGHT / 2);
}
static void map_touched(lv_event_t *event) {
  lv_event_code_t code = lv_event_get_code(event);
  if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING &&
      code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) {
    return;
  }
  lv_indev_t *input = lv_event_get_indev(event);
  if (!input) {
    return;
  }
  lv_point_t point;
  lv_indev_get_point(input, &point);
  if (code == LV_EVENT_PRESSED) {
    map_view.pressed = map_view.previous = point;
    map_view.touching = true;
    map_view.dragged = false;
    ui.zone_moving = false;
  } else if (code == LV_EVENT_PRESSING && map_view.touching) {
    int dx = point.x - map_view.pressed.x, dy = point.y - map_view.pressed.y;
    if (dx * dx + dy * dy >= 36) {
      map_view.dragged = true;
    }
    if (map_view.dragged) {
      pan_to(map_view.left + map_view.previous.x - point.x,
             map_view.top + map_view.previous.y - point.y);
    }
    map_view.previous = point;
  } else if (code == LV_EVENT_RELEASED && map_view.touching) {
    map_view.touching = false;
    if (!map_view.dragged) {
      lv_area_t area;
      lv_obj_get_coords(map_view.viewport, &area);
      ui.zone_x = map_view.left + LV_CLAMP(0, point.x - area.x1, MAP_WIDTH - 1);
      ui.zone_y = map_view.top + LV_CLAMP(0, point.y - area.y1, MAP_HEIGHT - 1);
      nearest();
    }
  } else if (code == LV_EVENT_PRESS_LOST) {
    map_view.touching = false;
  }
}
// Rasterize SVG at the requested resolution, rather than enlarging the 1x
// bitmap. Cache at most one zoom (4x RGB565 = 1,327,104 bytes), released on
// close.
static void map_render(void) {
  lv_obj_t *scratch = ui_area(ui.overlay,
                              0,
                              0,
                              MAP_WIDTH * map_view.zoom,
                              MAP_HEIGHT * map_view.zoom,
                              false);
  lv_obj_t *vector = lv_image_create(scratch);
  lv_image_set_src(vector, &map_svg);
  lv_obj_set_size(
      vector, MAP_WIDTH * map_view.zoom, MAP_HEIGHT * map_view.zoom);
  lv_image_set_inner_align(vector, LV_IMAGE_ALIGN_STRETCH);
  map_pixels = lv_snapshot_take(scratch, LV_COLOR_FORMAT_RGB565);
  lv_obj_delete(scratch);
  if (map_pixels) {
    lv_draw_buf_to_image(map_pixels, &map_image);
    lv_image_set_src(map_view.image, &map_image);
  } else {
    // Bounded low-memory fallback still draws the vector at the correct zoom.
    lv_image_set_src(map_view.image, &map_svg);
    lv_obj_set_size(
        map_view.image, MAP_WIDTH * map_view.zoom, MAP_HEIGHT * map_view.zoom);
    lv_image_set_inner_align(map_view.image, LV_IMAGE_ALIGN_STRETCH);
  }
}
void ui_zone_map_start(void) {
  map_view.zoom = 1;
  ui.zone_query[0] = 0;
  ui.zone_selected = 0;
  for (size_t i = 0; i < timezone_count(); ++i) {
    if (!strcmp(timezone_name(i),
                ui.settings.values.timezone[0] ? ui.settings.values.timezone
                                               : "Etc/UTC")) {
      ui.zone_selected = i;
      break;
    }
  }
  ui_zone_map_open(false);
}
void ui_zone_map_open(bool results) {
  ui_close_dialog();
  ui.zone_map = true;
  ui.zone_results = results;
  ui.zone_moving = false;
  ui.zone_map_focus = ui.zone_focus = 0;
  ui.dialog = DIALOG_ZONE;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, true);
  char query[80];
  snprintf(query,
           sizeof(query),
           "%s",
           ui.zone_query[0] ? ui.zone_query : "Search city or timezone...");
  ui.zone_map_controls[0] =
      ui_button(ui.overlay, query, 8, 6, 210, 28, ZONE_SEARCH);
  lv_obj_set_style_text_font(
      ui.zone_map_controls[0], &lv_font_montserrat_10, 0);
  ui.zone_map_controls[1] = ui_button(
      ui.overlay, results ? "Map" : "All zones", 224, 6, 88, 28, ZONE_MAP_LIST);
  if (results) {
    ui.zone_list = ui_area(ui.overlay, 8, 40, 304, 158, false);
    lv_obj_set_scrollable(ui.zone_list, true);
    lv_obj_set_scroll_dir(ui.zone_list, LV_DIR_VER);
    lv_obj_set_scroll_elastic(ui.zone_list, false);
    ui.zone_total = 0;
    for (size_t i = 0; i < timezone_count(); ++i) {
      if (!matches(timezone_name(i), ui.zone_query)) {
        continue;
      }
      lv_obj_t *row = ui_button(ui.zone_list,
                                timezone_name(i),
                                0,
                                ui.zone_total * 27,
                                298,
                                26,
                                ZONE_ENTRY + i);
      lv_obj_set_style_text_font(row, &lv_font_montserrat_10, 0);
      ++ui.zone_total;
    }
    if (!ui.zone_total) {
      ui_label(ui.zone_list,
               4,
               18,
               286,
               &lv_font_montserrat_12,
               "No matching timezone cities.\nTry a region or another name.",
               true);
    }
    ui.zone_map_controls[2] =
        ui_button(ui.overlay, "Back to map", 8, 205, 304, 28, ZONE_MAP_BACK);
    ui_zone_map_focus();
    return;
  }
  map_view.touching = false;
  map_view.viewport = ui_area(ui.overlay, 16, 38, MAP_WIDTH, MAP_HEIGHT, false);
  lv_obj_set_style_outline_width(map_view.viewport, 2, LV_STATE_FOCUSED);
  lv_obj_set_style_outline_color(
      map_view.viewport, lv_color_hex(0x159bd1), LV_STATE_FOCUSED);
  map_view.image = lv_image_create(map_view.viewport);
  lv_obj_set_clickable(map_view.image, false);
  map_render();
  lv_obj_set_clickable(map_view.viewport, true);
  lv_obj_add_event_cb(map_view.viewport, map_touched, LV_EVENT_ALL, NULL);
  ui.zone_map_controls[2] = map_view.viewport;
  ui.zone_marker = ui_area(map_view.viewport, 0, 0, 9, 9, false);
  lv_obj_set_style_radius(ui.zone_marker, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(ui.zone_marker, lv_color_hex(0xe65c39), 0);
  lv_obj_set_style_bg_opa(ui.zone_marker, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(ui.zone_marker, 1, 0);
  lv_obj_set_style_border_color(ui.zone_marker, lv_color_white(), 0);
  lv_obj_set_clickable(ui.zone_marker, false);
  char zoom_label[8];
  snprintf(zoom_label, sizeof(zoom_label), "%ux", map_view.zoom);
  lv_obj_t *zoom = ui_label(
      map_view.viewport, 258, 2, 28, &lv_font_montserrat_12, zoom_label, false);
  lv_obj_set_style_bg_color(zoom, lv_color_white(), 0);
  lv_obj_set_style_bg_opa(zoom, LV_OPA_80, 0);
  lv_obj_set_style_text_align(zoom, LV_TEXT_ALIGN_CENTER, 0);
  ui.zone_caption =
      ui_label(ui.overlay, 8, 185, 304, &lv_font_montserrat_12, "", false);
  ui.zone_map_controls[3] =
      ui_button(ui.overlay, "Cancel", 8, 207, 72, 28, ZONE_MAP_BACK);
  ui.zone_map_controls[4] =
      ui_button(ui.overlay, "-", 84, 207, 28, 28, ZONE_ZOOM_OUT);
  ui.zone_map_controls[5] =
      ui_button(ui.overlay, "+", 116, 207, 28, 28, ZONE_ZOOM_IN);
  ui.zone_map_controls[6] =
      ui_button(ui.overlay, "Use timezone", 150, 207, 162, 28, ZONE_USE);
  if (map_view.zoom == 1) {
    lv_obj_add_state(ui.zone_map_controls[4], LV_STATE_DISABLED);
  }
  if (map_view.zoom == MAP_ZOOM_MAX) {
    lv_obj_add_state(ui.zone_map_controls[5], LV_STATE_DISABLED);
  }
  selected_position();
  center_selection();
  ui_zone_map_focus();
}
void ui_zone_map_focus(void) {
  unsigned count = ui.zone_results ? 3 : 7;
  for (unsigned i = 0; i < count; ++i) {
    if (ui.zone_map_controls[i]) {
      if (ui.zone_map_focus == i) {
        lv_obj_add_state(ui.zone_map_controls[i], LV_STATE_FOCUSED);
      } else {
        lv_obj_remove_state(ui.zone_map_controls[i], LV_STATE_FOCUSED);
      }
    }
  }
  if (ui.zone_results) {
    for (unsigned i = 0; i < ui.zone_total; ++i) {
      lv_obj_t *row = lv_obj_get_child(ui.zone_list, i);
      if (ui.zone_map_focus == 3 && i == ui.zone_focus) {
        lv_obj_add_state(row, LV_STATE_FOCUSED);
      } else {
        lv_obj_remove_state(row, LV_STATE_FOCUSED);
      }
    }
  }
}
void ui_zone_map_back(void) {
  if (ui.zone_moving) {
    ui.zone_moving = false;
    selected_position();
    caption();
    ui.zone_map_focus = 6;
    ui_zone_map_focus();
  } else if (ui.zone_results) {
    ui_zone_map_open(false);
  } else {
    ui_close_dialog();
  }
}
void ui_zone_map_poll(uint32_t down) {
  unsigned directions = down & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT);
  if (ui.zone_moving) {
    if (map_view.zoom > 1) {
      int x = map_view.left, y = map_view.top;
      if (down & KEY_LEFT) {
        x -= 12;
      }
      if (down & KEY_RIGHT) {
        x += 12;
      }
      if (down & KEY_UP) {
        y -= 12;
      }
      if (down & KEY_DOWN) {
        y += 12;
      }
      pan_to(x, y);
      ui.zone_x = map_view.left + MAP_WIDTH / 2;
      ui.zone_y = map_view.top + MAP_HEIGHT / 2;
    } else {
      // At the full-world view there is no pan range; move the cursor instead.
      if (ui.zone_x < 0) {
        ui.zone_x = MAP_WIDTH / 2;
        ui.zone_y = MAP_HEIGHT / 2;
      }
      if (down & KEY_LEFT) {
        ui.zone_x = LV_MAX(0, ui.zone_x - 4);
      }
      if (down & KEY_RIGHT) {
        ui.zone_x = LV_MIN(MAP_WIDTH - 1, ui.zone_x + 4);
      }
      if (down & KEY_UP) {
        ui.zone_y = LV_MAX(0, ui.zone_y - 4);
      }
      if (down & KEY_DOWN) {
        ui.zone_y = LV_MIN(MAP_HEIGHT - 1, ui.zone_y + 4);
      }
    }
    caption();
    if (down & KEY_CONFIRM) {
      ui.zone_moving = false;
      nearest();
      ui.zone_map_focus = 6;
    }
  } else if (ui.zone_results && ui.zone_map_focus == 3) {
    if ((down & KEY_UP) && ui.zone_focus) {
      --ui.zone_focus;
    } else if ((down & KEY_UP) || (down & KEY_LEFT)) {
      ui.zone_map_focus = 0;
    }
    if ((down & KEY_DOWN) && ui.zone_focus + 1 < ui.zone_total) {
      ++ui.zone_focus;
    } else if (down & (KEY_DOWN | KEY_RIGHT)) {
      ui.zone_map_focus = 2;
    }
    if (ui.zone_map_focus == 3 && ui.zone_total) {
      lv_obj_t *row = lv_obj_get_child(ui.zone_list, ui.zone_focus);
      lv_obj_scroll_to_view(row, LV_ANIM_OFF);
      if (down & KEY_CONFIRM) {
        lv_obj_send_event(row, LV_EVENT_CLICKED, NULL);
        return;
      }
    }
  } else {
    if (ui.zone_results && (down & KEY_DOWN) && ui.zone_map_focus < 2 &&
        ui.zone_total) {
      ui.zone_map_focus = 3;
    } else if (directions) {
      unsigned count = ui.zone_results ? 3 : 7;
      bool forward = (directions & (KEY_RIGHT | KEY_DOWN)) != 0;
      if (forward && ui.zone_map_focus + 1 < count) {
        ++ui.zone_map_focus;
      } else if (!forward && ui.zone_map_focus) {
        --ui.zone_map_focus;
      }
    }
    if (down & KEY_CONFIRM) {
      if (!ui.zone_results && ui.zone_map_focus == 2) {
        ui.zone_moving = true;
        caption();
      } else {
        lv_obj_send_event(
            ui.zone_map_controls[ui.zone_map_focus], LV_EVENT_CLICKED, NULL);
        return;
      }
    }
  }
  ui_zone_map_focus();
}
bool ui_zone_map_activate(unsigned action) {
  if (action >= ZONE_ENTRY && action - ZONE_ENTRY < timezone_count()) {
    ui.zone_selected = action - ZONE_ENTRY;
    ui_zone_map_open(false);
  } else if (action == ZONE_SEARCH) {
    ui_keyboard_open(EDIT_ZONE_SEARCH);
  } else if (action == ZONE_MAP_LIST) {
    if (ui.zone_results) {
      ui_zone_map_open(false);
    } else {
      ui.zone_prefix[0] = 0;
      ui_zone_open(NULL);
    }
  } else if (action == ZONE_MAP_BACK) {
    ui_zone_map_back();
  } else if (action == ZONE_ZOOM_OUT || action == ZONE_ZOOM_IN) {
    unsigned zoom =
        action == ZONE_ZOOM_IN ? map_view.zoom * 2 : map_view.zoom / 2;
    if (zoom >= 1 && zoom <= MAP_ZOOM_MAX) {
      map_view.zoom = zoom;
      ui_zone_map_open(false);
      ui.zone_map_focus = action == ZONE_ZOOM_IN ? 5 : 4;
      ui_zone_map_focus();
    }
  } else if (action == ZONE_USE) {
    ui.settings_edit = ui.settings.values;
    snprintf(ui.settings_edit.timezone,
             sizeof(ui.settings_edit.timezone),
             "%s",
             timezone_name(ui.zone_selected));
    ui.settings_edit_ready = true;
    ui.action = APP_UI_EDIT_SETTINGS;
    ui_close_dialog();
  } else {
    return false;
  }
  return true;
}
