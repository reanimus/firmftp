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

static UiTransferRow *row_at(unsigned index) {
  UiTransferRow *row = &ui.transfer_rows[index];
  if (!row->card) {
    row->card = ui_area(ui.viewport, 0, 0, 298, 62, true);
    row->name =
        ui_label(row->card, 12, 6, 274, &lv_font_montserrat_14, "", false);
    row->direction =
        ui_label(row->card, 12, 27, 118, &lv_font_montserrat_12, "", false);
    row->amount =
        ui_label(row->card, 130, 27, 156, &lv_font_montserrat_12, "", false);
    lv_obj_set_style_text_align(row->amount, LV_TEXT_ALIGN_RIGHT, 0);
    row->peer =
        ui_label(row->card, 12, 45, 274, &lv_font_montserrat_10, "", false);
    lv_obj_set_style_text_color(row->peer, lv_color_hex(0x597383), 0);
    ++ui.transfer_row_count;
  }
  return row;
}

void ui_transfers_refresh(void) {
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
  lv_obj_set_hidden(ui.body, count != 0);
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
      bool moving = transfer->transferring;
      lv_obj_set_y(row->card, y);
      lv_obj_set_height(row->card, moving ? 62 : 44);
      y += moving ? 68 : 50;
      ui_set_text(
          row->name,
          moving ? (transfer->filename[0] ? transfer->filename : "Transfer")
                 : transfer->peer);
      ui_set_text(row->direction,
                  moving ? (transfer->uploading ? "Receiving" : "Sending")
                         : (transfer->authenticated ? "Ready" : "Signing in"));
      lv_obj_set_style_text_color(
          row->direction,
          lv_color_hex(moving ? (transfer->uploading ? 0x22794c : 0x087eaf)
                              : 0x597383),
          0);
      lv_obj_set_hidden(row->peer, !moving);
      if (moving) {
        format_amount(text, sizeof(text), transfer->bytes);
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
  // Delete only departed rows, never rebuild the list for a byte-count change.
  while (ui.transfer_row_count > count) {
    UiTransferRow *row = &ui.transfer_rows[--ui.transfer_row_count];
    lv_obj_delete(row->card);
    memset(row, 0, sizeof(*row));
  }
  lv_obj_update_layout(ui.viewport);
  lv_obj_scroll_by_bounded(ui.viewport, 0, 0, LV_ANIM_OFF);
}
