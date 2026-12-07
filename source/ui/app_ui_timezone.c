/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include "timezone.h"
#include <string.h>
#include <stdio.h>

// Only the current directory's immediate children have LVGL objects. Their
// count is bounded by the compiled catalogue; closing/changing directories
// releases the list. Browsing never competes for filesystem IPC ownership.
// selected_entry restores the parent row when returning from a subdirectory.
void ui_zone_open(const char *selected_entry) {
  ui_close_dialog();
  ui.zone_map = false;
  ui.dialog = DIALOG_ZONE;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, true);
  ui_label(ui.overlay,
           12,
           8,
           296,
           &lv_font_montserrat_14,
           ui.zone_prefix[0] ? ui.zone_prefix : "Choose timezone",
           false);
  char selected[96];
  snprintf(selected,
           sizeof(selected),
           "Current: %s",
           ui.settings.values.timezone[0] ? ui.settings.values.timezone
                                          : "fixed UTC offset");
  ui_label(ui.overlay, 12, 30, 296, &lv_font_montserrat_10, selected, false);
  ui.zone_list = ui_area(ui.overlay, 12, 52, 296, 144, false);
  lv_obj_set_scrollable(ui.zone_list, true);
  lv_obj_set_scroll_dir(ui.zone_list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(ui.zone_list, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_scroll_elastic(ui.zone_list, false);
  ui.zone_total = ui.zone_focus = 0;
  size_t prefix = strlen(ui.zone_prefix);
  char previous[64] = "";
  for (size_t i = 0; i < timezone_count(); ++i) {
    const char *name = timezone_name(i);
    if (strncmp(name, ui.zone_prefix, prefix)) {
      continue;
    }
    const char *child = name + prefix, *slash = strchr(child, '/');
    size_t length = slash ? (size_t)(slash - child + 1) : strlen(child);
    char entry[64];
    memcpy(entry, child, length);
    entry[length] = 0;
    if (!length || !strcmp(entry, previous)) {
      continue;
    }
    strcpy(previous, entry);
    unsigned index = ui.zone_total++;
    lv_obj_t *item = ui_button(
        ui.zone_list, entry, 2, index * 28 + 2, 286, 26, ZONE_ENTRY + i);
    lv_obj_set_style_text_font(item, &lv_font_montserrat_12, 0);
    if (selected_entry && !strcmp(entry, selected_entry)) {
      ui.zone_focus = index;
    }
  }
  ui.dialog_buttons[0] =
      ui_button(ui.overlay, "Back", 212, 204, 96, 28, ZONE_BACK);
  ui_refresh_focus();
  if (ui.zone_total) {
    lv_obj_update_layout(ui.zone_list);
    lv_obj_scroll_to_view(lv_obj_get_child(ui.zone_list, ui.zone_focus),
                          LV_ANIM_OFF);
  }
}

void ui_zone_back(void) {
  if (ui.zone_map) {
    ui_zone_map_back();
    return;
  }
  size_t length = strlen(ui.zone_prefix);
  if (!length) {
    ui_zone_map_open(false);
    return;
  }
  char selected[64];
  ui.zone_prefix[length - 1] = 0;
  char *slash = strrchr(ui.zone_prefix, '/');
  snprintf(
      selected, sizeof(selected), "%s/", slash ? slash + 1 : ui.zone_prefix);
  if (slash) {
    slash[1] = 0;
  } else {
    ui.zone_prefix[0] = 0;
  }
  ui_zone_open(selected);
}
void ui_zone_refresh_focus(void) {
  if (ui.dialog == DIALOG_ZONE && ui.zone_map) {
    ui_zone_map_focus();
    return;
  }
  if (ui.dialog == DIALOG_ZONE) {
    for (unsigned i = 0; i <= ui.zone_total; ++i) {
      lv_obj_t *item = i < ui.zone_total ? lv_obj_get_child(ui.zone_list, i)
                                         : ui.dialog_buttons[0];
      if (i == ui.zone_focus) {
        lv_obj_add_state(item, LV_STATE_FOCUSED);
      } else {
        lv_obj_remove_state(item, LV_STATE_FOCUSED);
      }
    }
  }
}
void ui_zone_poll(uint32_t down, uint32_t direction) {
  if (ui.zone_map) {
    ui_zone_map_poll(down);
    return;
  }
  // Use catalogue order, not screen coordinates: clipped rows must remain
  // reachable. Scroll only on directional input so touch drags stay put.
  if (down & (KEY_UP | KEY_DOWN)) {
    if (direction == KEY_UP && ui.zone_focus) {
      --ui.zone_focus;
    } else if (direction == KEY_DOWN && ui.zone_focus < ui.zone_total) {
      ++ui.zone_focus;
    }
    if (ui.zone_focus < ui.zone_total) {
      lv_obj_scroll_to_view(lv_obj_get_child(ui.zone_list, ui.zone_focus),
                            LV_ANIM_OFF);
    }
  }
  ui_refresh_focus();
  if (down & KEY_CONFIRM) {
    lv_obj_t *item = ui.zone_focus < ui.zone_total
                         ? lv_obj_get_child(ui.zone_list, ui.zone_focus)
                         : ui.dialog_buttons[0];
    lv_obj_send_event(item, LV_EVENT_CLICKED, NULL);
  }
}
bool ui_zone_activate(unsigned action) {
  if (ui.dialog == DIALOG_ZONE && ui.zone_map) {
    return ui_zone_map_activate(action);
  }
  if (ui.dialog == DIALOG_ZONE && action >= ZONE_ENTRY &&
      action - ZONE_ENTRY < timezone_count()) {
    const char *name = timezone_name(action - ZONE_ENTRY);
    size_t prefix = strlen(ui.zone_prefix);
    const char *slash = strchr(name + prefix, '/');
    size_t length = slash ? (size_t)(slash - name + 1) : strlen(name);
    if (length < sizeof(ui.zone_prefix)) {
      memcpy(ui.zone_prefix, name, length);
      ui.zone_prefix[length] = 0;
      if (slash) {
        ui_zone_open(NULL);
      } else if (timezone_name_valid(ui.zone_prefix)) {
        ui.settings_edit = ui.settings.values;
        memset(ui.settings_edit.timezone, 0, sizeof(ui.settings_edit.timezone));
        strcpy(ui.settings_edit.timezone, ui.zone_prefix);
        ui.settings_edit_ready = true;
        ui.action = APP_UI_EDIT_SETTINGS;
        ui_close_dialog();
      }
    }
  } else if (action == ZONE_BACK) {
    ui_zone_back();
  } else {
    return false;
  }
  return true;
}
