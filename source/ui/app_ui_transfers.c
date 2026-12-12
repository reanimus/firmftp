/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_ui_internal.h"
#include <stdio.h>
#include <string.h>

void ui_transfers_build(void) {
  // Core has already destroyed the old page and its children.
  memset(ui.transfer_rows, 0, sizeof(ui.transfer_rows));
  ui.transfer_row_count = 0;
  ui.transfer_summary =
      ui_label(ui.content, 12, 6, 296, &lv_font_montserrat_14, "", false);
  ui.transfer_hint = ui_label(
      ui.content, 214, 8, 94, &lv_font_montserrat_12, "A: Disconnect", false);
  lv_obj_set_style_text_align(ui.transfer_hint, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_style_text_color(ui.transfer_hint, lv_color_hex(0x087eaf), 0);
  ui.viewport = ui_area(ui.content, 8, 30, 304, 136, false);
  lv_obj_set_scrollable(ui.viewport, true);
  lv_obj_set_scroll_dir(ui.viewport, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(ui.viewport, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_width(ui.viewport, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(ui.viewport, LV_OPA_60, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(
      ui.viewport, lv_color_hex(0x6d9bb4), LV_PART_SCROLLBAR);
  ui.body =
      ui_label(ui.viewport, 14, 20, 272, &lv_font_montserrat_14, "", true);
  ui.recent_heading = ui_label(
      ui.viewport, 6, 0, 280, &lv_font_montserrat_12, "Recent files", false);
  for (unsigned i = 0; i < APP_UI_RECENT_FILES; ++i) {
    ui.recent_names[i] =
        ui_label(ui.viewport, 12, 0, 276, &lv_font_montserrat_14, "", false);
    ui.recent_results[i] =
        ui_label(ui.viewport, 12, 0, 276, &lv_font_montserrat_12, "", false);
  }
}

static void format_amount(char *output, size_t capacity, uint64_t bytes) {
  const char *units[] = {"B", "KiB", "MiB", "GiB"};
  unsigned unit = 0;
  uint64_t divisor = 1;
  while (unit < 3 && bytes / divisor >= 1024) {
    divisor *= 1024;
    ++unit;
  }
  if (!unit) {
    snprintf(output, capacity, "%llu B", (unsigned long long)bytes);
  } else {
    snprintf(output,
             capacity,
             "%llu.%llu %s",
             (unsigned long long)(bytes / divisor),
             (unsigned long long)((bytes % divisor) * 10 / divisor),
             units[unit]);
  }
}

static const AppUiTransfer *find_client(uint64_t id) {
  for (unsigned i = 0;
       id && i < ui.snapshot.client_count && i < APP_UI_MAX_CLIENTS;
       ++i) {
    if (ui.snapshot.clients[i].session_id == id) {
      return &ui.snapshot.clients[i];
    }
  }
  return NULL;
}

static void confirm_disconnect(uint64_t id) {
  const AppUiTransfer *client = find_client(id);
  if (!client || ui.dialog != DIALOG_NONE) {
    return;
  }
  ui.disconnect_slot = client->slot;
  ui.disconnect_id = id;
  ui.dialog = DIALOG_DISCONNECT;
  ui.overlay = ui_area(ui.screen, 0, 0, 320, 240, false);
  lv_obj_set_style_bg_opa(ui.overlay, LV_OPA_COVER, 0);
  lv_obj_t *card = ui_area(ui.overlay, 8, 8, 304, 224, true);
  ui_label(
      card, 12, 10, 280, &lv_font_montserrat_20, "Disconnect client?", false);
  char message[192];
  snprintf(message,
           sizeof(message),
           "Connection %u   /   %s\n\nAny transfer on this connection will "
           "stop. Other connections will stay open.",
           client->slot + 1,
           client->peer);
  ui.dialog_body =
      ui_label(card, 12, 42, 280, &lv_font_montserrat_14, message, true);
  ui.dialog_buttons[0] =
      ui_button(card, "Cancel", 8, 180, 134, 34, CLOSE_DIALOG);
  ui.dialog_buttons[1] =
      ui_button(card, "Disconnect", 150, 180, 146, 34, APP_UI_DISCONNECT);
  ui.dialog_count = 2;
  ui.dialog_focus = 0;
  ui_refresh_focus();
}

uint64_t app_ui_disconnect_target(unsigned *slot) {
  *slot = ui.disconnect_slot;
  return ui.disconnect_id;
}

static void row_touch(lv_event_t *event) {
  UiTransferRow *row = lv_event_get_user_data(event);
  if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
    row->pressed = row->id;
  } else if (row->pressed == row->id) {
    confirm_disconnect(row->id);
  }
}

static void highlight(UiTransferRow *row) {
  bool selected = row->id && row->id == ui.selected_client;
  lv_obj_set_style_border_color(
      row->card, lv_color_hex(selected ? 0x138ece : 0xb9d4df), 0);
  lv_obj_set_style_border_width(row->card, selected ? 2 : 1, 0);
}

void ui_transfers_input(uint32_t down) {
  unsigned count = ui.transfer_row_count;
  unsigned index = 0;
  while (index < count && ui.transfer_rows[index].id != ui.selected_client) {
    ++index;
  }
  if (down & (KEY_UP | KEY_DOWN)) {
    bool up = down & KEY_UP;
    if (!count || !ui.transfer_rows[0].id || (up && !index) ||
        (!up && index + 1 == count) ||
        (index == count && lv_obj_get_scroll_y(ui.viewport) > 0)) {
      lv_obj_scroll_by_bounded(ui.viewport, 0, up ? 28 : -28, LV_ANIM_OFF);
      return;
    }
    index = index == count ? 0 : (up ? index - 1 : index + 1);
    ui.selected_client = ui.transfer_rows[index].id;
    for (unsigned i = 0; i < count; ++i) {
      highlight(&ui.transfer_rows[i]);
    }
    lv_obj_scroll_to_view(ui.transfer_rows[index].card, LV_ANIM_OFF);
  } else if ((down & KEY_CONFIRM) && index < count) {
    lv_area_t row, viewport;
    lv_obj_get_coords(ui.transfer_rows[index].card, &row);
    lv_obj_get_coords(ui.viewport, &viewport);
    if (row.y1 >= viewport.y1 && row.y2 <= viewport.y2) {
      confirm_disconnect(ui.selected_client);
    }
  }
}

static UiTransferRow *row_at(unsigned index) {
  UiTransferRow *row = &ui.transfer_rows[index];
  if (!row->card) {
    row->card = ui_area(ui.viewport, 0, 0, 298, 62, true);
    lv_obj_set_clickable(row->card, true);
    lv_obj_add_event_cb(row->card, row_touch, LV_EVENT_PRESSED, row);
    lv_obj_add_event_cb(row->card, row_touch, LV_EVENT_CLICKED, row);
    row->name =
        ui_label(row->card, 12, 6, 274, &lv_font_montserrat_14, "", false);
    row->direction =
        ui_label(row->card, 12, 24, 82, &lv_font_montserrat_12, "", false);
    row->amount =
        ui_label(row->card, 94, 24, 192, &lv_font_montserrat_12, "", false);
    lv_obj_set_style_text_align(row->amount, LV_TEXT_ALIGN_RIGHT, 0);
    row->peer =
        ui_label(row->card, 12, 40, 169, &lv_font_montserrat_10, "", false);
    lv_obj_set_style_text_color(row->peer, lv_color_hex(0x597383), 0);
    row->progress =
        ui_label(row->card, 181, 40, 105, &lv_font_montserrat_10, "", false);
    lv_obj_set_style_text_align(row->progress, LV_TEXT_ALIGN_RIGHT, 0);
    row->bar = ui_progress_bar(row->card, 12, 54, 274, 4);
    ++ui.transfer_row_count;
  }
  return row;
}

static void show_progress(UiTransferRow *row, const AppUiTransfer *transfer) {
  bool known = transfer->transferring && transfer->download_total &&
               !transfer->cancelling;
  lv_obj_set_hidden(row->progress, !known);
  lv_obj_set_hidden(row->bar, !known);
  if (!known) {
    return;
  }
  uint64_t total = transfer->download_total;
  uint64_t sent = transfer->bytes < total ? transfer->bytes : total;
  unsigned percent = (unsigned)(sent * 100 / total);
  lv_bar_set_value(row->bar, (int32_t)percent, LV_ANIM_OFF);
  char text[48];
  uint64_t rate = transfer->bytes_per_second;
  if (transfer->rate_valid && rate && sent < total) {
    uint32_t seconds = (uint32_t)(1 + (total - sent - 1) / rate);
    if (seconds < 3600) {
      snprintf(text,
               sizeof(text),
               "%u%%  %u:%02u left",
               percent,
               (unsigned)(seconds / 60),
               (unsigned)(seconds % 60));
    } else {
      snprintf(text, sizeof(text), "%u%%  1h+ left", percent);
    }
  } else {
    snprintf(text, sizeof(text), "%u%%", percent);
  }
  ui_set_text(row->progress, text);
}

static void show_recent_files(int y) {
  unsigned count = ui.snapshot.recent_count;
  lv_obj_set_hidden(ui.recent_heading, !count);
  lv_obj_set_y(ui.recent_heading, y);
  y += 20;
  for (unsigned i = 0; i < APP_UI_RECENT_FILES; ++i) {
    lv_obj_set_hidden(ui.recent_names[i], i >= count);
    lv_obj_set_hidden(ui.recent_results[i], i >= count);
    if (i >= count) {
      continue;
    }
    const AppUiFileResult *file = &ui.snapshot.recent[i];
    lv_obj_set_y(ui.recent_names[i], y);
    lv_obj_set_y(ui.recent_results[i], y + 18);
    ui_set_text(ui.recent_names[i], file->filename);
    char text[80], amount[32];
    if (file->failed) {
      snprintf(text, sizeof(text), "Failed: %s", file->reason);
    } else if (file->cancelled) {
      snprintf(text,
               sizeof(text),
               "%s cancelled",
               file->uploading ? "Upload" : "Download");
    } else {
      format_amount(amount, sizeof(amount), file->bytes);
      snprintf(text,
               sizeof(text),
               "%s  %s",
               file->uploading ? "Received" : "Sent",
               amount);
    }
    ui_set_text(ui.recent_results[i], text);
    lv_obj_set_style_text_color(ui.recent_results[i],
                                lv_color_hex(file->failed      ? 0xb3261e
                                             : file->cancelled ? 0x597383
                                                               : 0x22794c),
                                0);
    y += 42;
  }
}

void ui_transfers_refresh(void) {
  if (ui.dialog == DIALOG_DISCONNECT && !find_client(ui.disconnect_id)) {
    ui_close_dialog();
  }
  if (!find_client(ui.selected_client)) {
    ui.selected_client = 0;
  }
  unsigned count = ui.snapshot.client_count;
  if (count > APP_UI_MAX_CLIENTS) {
    count = APP_UI_MAX_CLIENTS;
  }
  unsigned active = 0;
  for (unsigned index = 0; index < count; ++index) {
    active += ui.snapshot.clients[index].transferring;
  }
  char text[80];
  snprintf(text,
           sizeof(text),
           "%u active / %u connection%s",
           active,
           count,
           count == 1 ? "" : "s");
  ui_set_text(ui.transfer_summary, text);
  lv_obj_set_hidden(ui.transfer_hint, !count);
  lv_obj_set_hidden(ui.body, count != 0 || ui.snapshot.recent_count != 0);
  if (!count) {
    ui_set_text(ui.body,
                ui.snapshot.ready
                    ? "Ready for transfers\n\nConnect an FTP client to send or "
                      "receive files."
                    : "Not connected\n\nSee Connect for network status.");
  }

  unsigned row_index = 0;
  int y = 0;
  // Active first, stable snapshot order within each group. Reuse existing
  // widgets on periodic snapshots so byte updates do not reset scroll position.
  for (unsigned group = 0; group < 2; ++group) {
    for (unsigned index = 0; index < count; ++index) {
      const AppUiTransfer *transfer = &ui.snapshot.clients[index];
      if (transfer->transferring != (group == 0)) {
        continue;
      }
      UiTransferRow *row = row_at(row_index++);
      row->id = transfer->session_id;
      if (!ui.selected_client) {
        ui.selected_client = row->id;
      }
      highlight(row);
      bool moving = transfer->transferring;
      lv_obj_set_y(row->card, y);
      lv_obj_set_height(row->card, moving ? 62 : 44);
      y += moving ? 68 : 50;
      ui_set_text(
          row->name,
          moving ? (transfer->filename[0] ? transfer->filename : "Transfer")
                 : transfer->peer);
      ui_set_text(row->direction,
                  moving ? (transfer->cancelling  ? "Stopping"
                            : transfer->listing   ? "Listing"
                            : transfer->finishing ? "Saving"
                            : transfer->uploading ? "Receiving"
                                                  : "Sending")
                         : (transfer->authenticated ? "Ready" : "Signing in"));
      lv_obj_set_style_text_color(
          row->direction,
          lv_color_hex(moving ? (transfer->uploading ? 0x22794c : 0x087eaf)
                              : 0x597383),
          0);
      lv_obj_set_hidden(row->peer, !moving);
      show_progress(row, transfer);
      if (moving) {
        if (transfer->rate_valid && !transfer->finishing &&
            !transfer->cancelling) {
          char rate[32], amount[32];
          format_amount(rate, sizeof(rate), transfer->bytes_per_second);
          format_amount(amount, sizeof(amount), transfer->bytes);
          snprintf(text, sizeof(text), "%s  %s/s", amount, rate);
        } else {
          format_amount(text, sizeof(text), transfer->bytes);
        }
        ui_set_text(row->amount, text);
        snprintf(text,
                 sizeof(text),
                 "%s / Connection %u",
                 transfer->peer,
                 transfer->slot + 1);
        ui_set_text(row->peer, text);
      } else {
        snprintf(text, sizeof(text), "Connection %u", transfer->slot + 1);
        ui_set_text(row->amount, text);
      }
    }
  }
  show_recent_files(y);
  // Delete only departed rows, never rebuild the list for a byte-count change.
  while (ui.transfer_row_count > count) {
    UiTransferRow *row = &ui.transfer_rows[--ui.transfer_row_count];
    lv_obj_delete(row->card);
    memset(row, 0, sizeof(*row));
  }
  lv_obj_update_layout(ui.viewport);
  lv_obj_scroll_by_bounded(ui.viewport, 0, 0, LV_ANIM_OFF);
}
