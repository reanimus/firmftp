/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "fs.h"
#include "drivers/pxi.h"
#include "ipc_handler.h"
#include "arm11/console.h"
#include "arm11/fmt.h"
#include "arm11/drivers/hid.h"
#include "drivers/gfx.h"
#include "platform.h"
#include "legacy_config.h"
#include "ftp_memory.h"
#include "log_native.h"
#include "build_id.h"
#include "ftp.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

FTP_WORK EventLog runtime_log;
// Process-lifetime newlib/FCRAM allocation: the debug FIFO is too large for
// the fixed IPC workspace. Only the separate aligned batch reaches ARM9.
// Never release this object while an asynchronous file operation owns it.
static LogFile *file;
static FTP_WORK char boot_history[LOG_SCROLLBACK_MIN];
static PrintConsole top;
static bool configured;
static bool service;
static bool (*pump_ui)(void);
static uint32_t previous;
static uint32_t redraw;
static uint64_t elapsed;
static uint64_t last_sequence;
static uint64_t last_rows;
static size_t scroll;
static uint32_t repeat_key;
static uint32_t repeat_time;
static bool repeating;
static FTP_WORK char view[LOG_ROWS][LOG_COLUMNS + 1];
static FTP_WORK alignas(32) char path[112], rename_path[112];
static unsigned probe_step;
static int probe_error;
static bool probe_present;
static void log_path(char *out, size_t n, unsigned slot) {
  if (slot) {
    snprintf(out, n, "sdmc:/3ds/firmftp/events.%u.log", slot);
  } else {
    snprintf(out, n, "sdmc:/3ds/firmftp/events.log");
  }
}

static FTP_WORK alignas(32) char batch[LOG_BATCH];
static FTP_WORK alignas(32) uint32_t handle[8];
static FTP_WORK alignas(32) uint32_t count[8];
static uint32_t ms(void) {
  uint32_t now = platform_ticks();
  elapsed += (uint32_t)(now - previous);
  previous = now;
  uint64_t stamp = elapsed / platform_ticks_per_ms();
  event_log_time(&runtime_log, stamp);
  return (uint32_t)stamp;
}

static bool begin(
    void *ctx, LogOp op, unsigned slot, const char *data, size_t n) {
  (void)ctx;
  u32 args[5] = {0}, cmd = 0, words = 0;
  if (slot >= LOG_FILE_MAX_COUNT) {
    platform_fault("LOG_SLOT");
  }
  switch (op) {
    case LOG_OPEN:
      log_path(path, sizeof(path), slot);
      cmd = IPC_CMD9_FOPEN;
      args[0] = (u32)path;
      args[1] = sizeof(path);
      args[2] = (u32)&handle;
      args[3] = 32;
      args[4] = FA_WRITE | FA_CREATE_NEW;
      words = 5;
      break;
    case LOG_HEADER_WRITE:
    case LOG_WRITE:
      memcpy(batch, data, n);
      count[0] = 0;
      cmd = IPC_CMD9_FWRITE;
      args[0] = (u32)batch;
      args[1] = n;
      args[2] = (u32)&count;
      args[3] = 32;
      args[4] = handle[0];
      words = 5;
      break;
    case LOG_SYNC:
      cmd = IPC_CMD9_FSYNC;
      args[0] = handle[0];
      words = 1;
      break;
    case LOG_CLOSE:
      cmd = IPC_CMD9_FCLOSE;
      args[0] = handle[0];
      words = 1;
      break;
    case LOG_CHECK:
      log_path(path, sizeof(path), slot);
      cmd = IPC_CMD9_FOPEN;
      args[0] = (u32)path;
      args[1] = sizeof(path);
      args[2] = (u32)handle;
      args[3] = 32;
      args[4] = FA_READ;
      words = 5;
      break;
    case LOG_REMOVE:
      log_path(path, sizeof(path), slot);
      cmd = IPC_CMD9_FUNLINK;
      args[0] = (u32)path;
      args[1] = sizeof(path);
      words = 2;
      break;
    case LOG_RENAME:
      if (slot + 1 >= LOG_FILE_MAX_COUNT) {
        platform_fault("LOG_SLOT");
      }
      log_path(path, sizeof(path), slot);
      log_path(rename_path, sizeof(rename_path), slot + 1);
      cmd = IPC_CMD9_FRENAME;
      args[0] = (u32)path;
      args[1] = sizeof(path);
      args[2] = (u32)rename_path;
      args[3] = sizeof(rename_path);
      words = 4;
      break;
  }
  bool accepted = PXI_beginCmd(cmd, args, words);
  if (accepted && op == LOG_CHECK) {
    probe_step = 1;
    probe_error = 0;
    probe_present = false;
  }
  return accepted;
}

static bool poll(void *ctx, int *error, size_t *bytes) {
  (void)ctx;
  u32 result;
  if (!PXI_pollCmd(&result)) {
    return false;
  }
  if (probe_step == 1) {
    if (result == RES_FR_NO_FILE) {
      probe_step = 0;
      *error = 0;
      *bytes = 0;
      return true;
    }
    if (result) {
      probe_step = 0;
      *error = (int)result;
      *bytes = 0;
      return true;
    }
    u32 args[] = {
        (u32)batch, sizeof(LOG_FILE_MAGIC) - 1, (u32)count, 32, handle[0]};
    if (!PXI_beginCmd(IPC_CMD9_FREAD, args, 5)) {
      platform_fault("LOG_PROBE_OWNER");
    }
    probe_step = 3;
    return false;
  }
  if (probe_step == 3) {
    probe_error =
        result ? (int)result
        : count[0] != sizeof(LOG_FILE_MAGIC) - 1 ||
                memcmp(batch, LOG_FILE_MAGIC, sizeof(LOG_FILE_MAGIC) - 1)
            ? -4
            : 0;
    probe_present = !probe_error;
    u32 h = handle[0];
    if (!PXI_beginCmd(IPC_CMD9_FCLOSE, &h, 1)) {
      platform_fault("LOG_PROBE_OWNER");
    }
    probe_step = 5;
    return false;
  }
  if (probe_step == 5) {
    probe_step = 0;
    *error = result ? (int)result : probe_error;
    *bytes = probe_present ? 1 : 0;
    return true;
  }
  *error = (int)result;
  *bytes = count[0];
  return true;
}

static void timeout(void *ctx) {
  (void)ctx;
  platform_fault("LOG_IPC_TIMEOUT");
}

bool log_native_storage_busy(void) {
  return configured && file->pending;
}

void log_native_init(bool (*pump)(void)) {
  pump_ui = pump;
  previous = platform_ticks();
  event_log_init(&runtime_log, 0, boot_history, sizeof(boot_history));
  PrintConsole *saved = consoleSelect(NULL);
  consoleInit(GFX_LCD_TOP, &top);
  consoleSelect(saved);
  last_sequence = UINT64_MAX;
}

static bool drain(void *ctx) {
  (void)ctx;
  uint32_t start = ms();
  uint64_t before = file->cursor;
  // No application callbacks here: they could recursively emit or reuse the
  // FTP buffer whose result is latched by storage_yield. One bounded SD batch.
  while (file->cursor == before && !file->failed && !file->finished) {
    uint32_t now = ms();
    if ((uint32_t)(now - start) >= 5000) {
      // A full log FIFO must not panic over a legitimate long FTP/rotation
      // job or block the application for ten minutes. Fail the file sink;
      // its in-flight buffers remain owned and are drained by normal ticks.
      return false;
    }
    if (!file->pending && !ftp_native_storage_yield()) {
      continue;
    }
    log_file_tick(file, now, true);
  }
  return !file->failed && !file->finished;
}

void log_native_configure(LogLevel display_level,
                          LogLevel file_level,
                          bool enabled,
                          size_t bytes,
                          size_t file_bytes,
                          unsigned keep_files) {
  if (configured) {
    return;
  }
  char *history = malloc(bytes);
  if (!history) {
    platform_fault("LOG_SCROLLBACK_ALLOC");
  }
  file = malloc(sizeof(*file));
  if (!file) {
    platform_fault("LOG_FILE_ALLOC");
  }
  event_log_levels(&runtime_log, display_level, file_level);
  // Replay boot entries using the file threshold before screen filtering can
  // discard them. Configuration is now known; the boot ring is bounded.
  const LogIo io = {NULL, begin, poll, timeout, RES_FR_EXIST, drain};
  log_file_init(file, &runtime_log, &io, enabled, ms());
  if (!event_log_resize(&runtime_log, history, bytes)) {
    platform_fault("LOG_SCROLLBACK_SIZE");
  }
  configured = true;
  last_sequence = UINT64_MAX;
  last_rows = runtime_log.rows_added;
  if (!log_file_rotate_config(file, file_bytes, keep_files, FIRMFTP_BUILD_ID)) {
    platform_fault("LOG_ROTATION_CONFIG");
  }
  event_log(&runtime_log,
            LOG_DEBUG,
            "logging",
            "Display %s; file %s (%s); scrollback %lu bytes",
            event_log_level_name(display_level),
            event_log_level_name(file_level),
            enabled ? "enabled" : "disabled",
            (unsigned long)bytes);
}

void log_native_poll(void) {
  if (configured && service) {
    log_file_tick(file, ms(), false);
  }
}

void log_native_resume(void) {
  service = true;
}

static bool no_begin(
    void *ctx, LogOp op, unsigned slot, const char *data, size_t n) {
  (void)ctx;
  (void)op;
  (void)slot;
  (void)data;
  (void)n;
  return false;
}

void log_native_pause(void) {
  service = false;
  // Poll the outstanding owner only. Never submit another logger operation.
  while (configured && file->pending) {
    // tick normally may schedule a successor: suppress begin until drained.
    if (pump_ui) {
      (void)pump_ui();
    }
    uint32_t now = ms();
    // log_file_tick enforces the outstanding operation's response budget.
    // The engine's begin hook is temporarily withheld below.
    file->io.begin = no_begin;
    log_file_tick(file, now, false);
    file->io.begin = begin;
  }
}

void log_native_flush(bool finish) {
  log_native_pause();
  if (!configured || !file->enabled || file->finished) {
    return;
  }
  if (finish) {
    log_file_finish(file);
  }
  uint32_t start = ms();
  uint32_t previous_poll = start;
  bool expired = false;
  while (!file->finished && (file->pending || !file->opened || file->dirty ||
                             file->cursor < file->queued || finish)) {
    if (pump_ui) {
      (void)pump_ui();
    }
    uint32_t now = ms();
    // Rotation deletion has its own ten-minute ceiling. Keep the ordinary
    // flush/close budgets without charging this legitimate chain traversal.
    if (file->pending && file->op == LOG_REMOVE) {
      start += now - previous_poll;
    }
    previous_poll = now;
    if (!expired && (uint32_t)(now - start) >= 30000) {
      expired = true;
      file->failed = true;
      file->closing = true;
      event_log(&runtime_log,
                LOG_ERROR,
                "log file",
                "Flush deadline reached; SD logging stopped");
    }
    if ((uint32_t)(now - start) >= 35000) {
      timeout(NULL);
    }
    log_file_tick(file, now, true);
    log_native_tick(0);
  }
  if (finish) {
    last_sequence = UINT64_MAX;
    redraw = ms() - 250;
    log_native_tick(0);
  }
}

void log_native_input(uint32_t held, uint32_t down) {
  uint32_t now = ms(), direction = held & (KEY_DUP | KEY_DDOWN);
  uint32_t move = down & (KEY_DLEFT | KEY_DRIGHT);
  // Opposing directions cancel. Page/live controls remain edge-triggered.
  if (direction == (KEY_DUP | KEY_DDOWN) || move) {
    direction = 0;
  }
  if (!direction) {
    repeat_key = 0;
    repeating = false;
  } else if (direction != repeat_key || (down & direction)) {
    repeat_key = direction;
    repeat_time = now;
    repeating = false;
    move |= direction;
  } else if ((uint32_t)(now - repeat_time) >= (repeating ? 75u : 400u)) {
    // At most one row per pump: never catch up in a burst after slow I/O.
    repeat_time = now;
    repeating = true;
    move |= direction;
  }
  log_native_tick(move);
}

void log_native_tick(uint32_t keys) {
  uint32_t now = ms();
  bool input = keys & (KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT);
  if (!input && (uint32_t)(now - redraw) < 250) {
    return;
  }
  if (!input && last_sequence == runtime_log.next) {
    return;
  }
  size_t total = event_log_rows(&runtime_log, LOG_COLUMNS);
  if (scroll && last_sequence != UINT64_MAX) {
    scroll += (size_t)(runtime_log.rows_added - last_rows);
  }
  last_rows = runtime_log.rows_added;
  if (keys & KEY_DUP) {
    scroll += 1;
  }
  if (keys & KEY_DLEFT) {
    scroll += 22;
  }
  if (keys & KEY_DDOWN) {
    scroll = scroll ? scroll - 1 : 0;
  }
  if (keys & KEY_DRIGHT) {
    scroll = 0;
  }
  size_t maximum = total > 22 ? total - 22 : 0;
  if (scroll > maximum) {
    scroll = maximum;
  }
  redraw = now;
  last_sequence = runtime_log.next;
  event_log_view(&runtime_log,
                 scroll,
                 LOG_ROWS,
                 LOG_COLUMNS,
                 &view[0][0],
                 LOG_COLUMNS + 1);
  PrintConsole *saved = consoleSelect(&top);
  ee_printf("\x1b[1;1HDisplay %-5s | File %-5s %-6s | %-7s                 ",
            event_log_level_name(runtime_log.level),
            event_log_level_name(runtime_log.file_level),
            !configured || !file->enabled ? "off"
            : file->failed                ? "FAILED"
            : file->finished              ? "closed"
                                          : "on",
            scroll ? "history" : "live");
  ee_printf(
      "\x1b[2;1HUp/down: hold to scroll  Left: page back  Right: live        "
      " ");
  // Explicit positioning redraws all 66 columns without advancing the last row.
  for (unsigned i = 0; i < 22; ++i) {
    ee_printf("\x1b[%u;1H%s", i + 3, view[i]);
  }
  consoleSelect(saved);
  GFX_flushBuffers();
}
