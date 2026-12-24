/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "fs.h"
#include "drivers/pxi.h"
#include "ipc_arguments.h"
#include "arm11/drivers/hid.h"
#include "platform.h"
#include "legacy_config.h"
#include "ftp_memory.h"
#include "log_native.h"
#include "settings.h"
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
static LogDisplay display_rows;
static unsigned visible_rows = LOG_ROWS;
static LogDisplayStatus last_status;
static bool configured;
static bool service;
static bool emergency;
// Borrowed literal naming what forced the cutoff, for the final marker.
static const char *emergency_reason;
static bool media_lost;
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
// The level of the entry behind each visible row; the viewer colors by it.
static LogLevel view_levels[LOG_ROWS];
static FTP_WORK alignas(32) char path[112], rename_path[112];
// A rotation probe owns its file handle until CLOSE completes, including when
// READ fails or the header belongs to another application. Only then may the
// rotation engine decide whether this path is safe to rename/remove.
typedef enum {
  LOG_PROBE_IDLE,
  LOG_PROBE_OPEN_PENDING,
  LOG_PROBE_READ_PENDING,
  LOG_PROBE_CLOSE_PENDING,
} LogProbeState;
static LogProbeState probe_state;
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
  // Allow only the final blocking flush to start new work after POWER_HELD.
  // The foreground FTP cleanup needs the shared storage channel first.
  if (media_lost || (emergency && service)) {
    return false;
  }
  // FOPEN/FWRITE have the largest argument layout used here. PXI copies these
  // words; the separate aligned path/batch/output buffers live until poll.
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FWRITE)] = {0};
  uint32_t command = 0;
  if (slot >= LOG_FILE_MAX_COUNT) {
    platform_fault("LOG_SLOT");
  }
  switch (op) {
    case LOG_OPEN:
      log_path(path, sizeof(path), slot);
      command = IPC_CMD9_FOPEN;
      ipc_set_buffer(arguments, 0, path, sizeof(path));
      ipc_set_buffer(arguments, 1, handle, sizeof(handle));
      ipc_set_parameter(arguments, command, 0, FA_WRITE | FA_CREATE_NEW);
      break;
    case LOG_HEADER_WRITE:
    case LOG_WRITE:
      memcpy(batch, data, n);
      count[0] = 0;
      command = IPC_CMD9_FWRITE;
      ipc_set_buffer(arguments, 0, batch, n);
      ipc_set_buffer(arguments, 1, count, sizeof(count));
      ipc_set_parameter(arguments, command, 0, handle[0]);
      break;
    case LOG_SYNC:
      command = IPC_CMD9_FSYNC;
      ipc_set_parameter(arguments, command, 0, handle[0]);
      break;
    case LOG_CLOSE:
      command = IPC_CMD9_FCLOSE;
      ipc_set_parameter(arguments, command, 0, handle[0]);
      break;
    case LOG_CHECK:
      log_path(path, sizeof(path), slot);
      command = IPC_CMD9_FOPEN;
      ipc_set_buffer(arguments, 0, path, sizeof(path));
      ipc_set_buffer(arguments, 1, handle, sizeof(handle));
      ipc_set_parameter(arguments, command, 0, FA_READ);
      break;
    case LOG_REMOVE:
      log_path(path, sizeof(path), slot);
      command = IPC_CMD9_FUNLINK;
      ipc_set_buffer(arguments, 0, path, sizeof(path));
      break;
    case LOG_RENAME:
      if (slot + 1 >= LOG_FILE_MAX_COUNT) {
        platform_fault("LOG_SLOT");
      }
      log_path(path, sizeof(path), slot);
      log_path(rename_path, sizeof(rename_path), slot + 1);
      command = IPC_CMD9_FRENAME;
      ipc_set_buffer(arguments, 0, path, sizeof(path));
      ipc_set_buffer(arguments, 1, rename_path, sizeof(rename_path));
      break;
  }
  bool accepted = PXI_beginCmd(command, arguments, FIRMFTP_IPC_WORDS(command));
  if (accepted && op == LOG_CHECK) {
    probe_state = LOG_PROBE_OPEN_PENDING;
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
  if (probe_state == LOG_PROBE_OPEN_PENDING) {
    if (result == RES_FR_NO_FILE) {
      probe_state = LOG_PROBE_IDLE;
      *error = 0;
      *bytes = 0;
      return true;
    }
    if (result) {
      probe_state = LOG_PROBE_IDLE;
      *error = (int)result;
      *bytes = 0;
      return true;
    }
    uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FREAD)] = {0};
    ipc_set_buffer(arguments, 0, batch, sizeof(LOG_FILE_MAGIC) - 1);
    ipc_set_buffer(arguments, 1, count, sizeof(count));
    ipc_set_parameter(arguments, IPC_CMD9_FREAD, 0, handle[0]);
    if (!PXI_beginCmd(
            IPC_CMD9_FREAD, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FREAD))) {
      platform_fault("LOG_PROBE_OWNER");
    }
    probe_state = LOG_PROBE_READ_PENDING;
    return false;
  }
  if (probe_state == LOG_PROBE_READ_PENDING) {
    probe_error =
        result ? (int)result
        : count[0] != sizeof(LOG_FILE_MAGIC) - 1 ||
                memcmp(batch, LOG_FILE_MAGIC, sizeof(LOG_FILE_MAGIC) - 1)
            ? -4
            : 0;
    probe_present = !probe_error;
    uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_FCLOSE)] = {0};
    ipc_set_parameter(arguments, IPC_CMD9_FCLOSE, 0, handle[0]);
    if (!PXI_beginCmd(
            IPC_CMD9_FCLOSE, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_FCLOSE))) {
      platform_fault("LOG_PROBE_OWNER");
    }
    probe_state = LOG_PROBE_CLOSE_PENDING;
    return false;
  }
  if (probe_state == LOG_PROBE_CLOSE_PENDING) {
    probe_state = LOG_PROBE_IDLE;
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

bool log_native_storage_window(void) {
  return service && !media_lost && !log_native_storage_busy();
}

bool log_native_storage_available(void) {
  return configured && log_native_storage_window();
}

bool log_native_storage_busy(void) {
  return settings_busy_native() || (configured && file->pending);
}

void log_native_init(bool (*pump)(void)) {
  pump_ui = pump;
  previous = platform_ticks();
  event_log_init(&runtime_log, 0, boot_history, sizeof(boot_history));
  // The viewer colors each row by level, so the screen leaves the "[I]" tag
  // out and gains three columns. Log files keep it.
  event_log_display_tags(&runtime_log, false);
  last_sequence = UINT64_MAX;
}

void log_native_display(LogDisplay display, unsigned rows) {
  if (display && (!rows || rows > LOG_ROWS)) {
    return;
  }
  display_rows = display;
  visible_rows = display ? rows : LOG_ROWS;
  scroll = 0;
  last_sequence = UINT64_MAX;
  redraw = ms() - 250;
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
    settings_poll_native();
    if (settings_busy_native() ||
        (!file->pending && !ftp_native_storage_yield())) {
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

static char *reserved_history;
static bool disabled_by_user;

void log_native_cancel(void) {
  free(reserved_history);
  reserved_history = NULL;
}

bool log_native_prepare(size_t bytes, bool enabled) {
  if (!configured || reserved_history ||
      (enabled && file->closing && !file->finished)) {
    return false;
  }
  if (runtime_log.capacity != bytes) {
    reserved_history = malloc(bytes);
    return reserved_history != NULL;
  }
  return true;
}

void log_native_apply(size_t bytes, bool enabled, size_t limit, unsigned keep) {
  if (reserved_history) {
    char *old = runtime_log.buffer;
    if (!event_log_resize(&runtime_log, reserved_history, bytes)) {
      platform_fault("LOG_SCROLLBACK_SIZE");
    }
    reserved_history = NULL;
    free(old);
    scroll = 0;
    last_sequence = UINT64_MAX;
    last_rows = runtime_log.rows_added;
  }
  disabled_by_user = !enabled;
  if (!enabled) {
    if (file->enabled && !file->closing) {
      log_file_finish(file);
    }
    return;
  }
  if (!file->enabled || (file->finished && !file->failed)) {
    // Never replay the display history into a newly enabled file. It may
    // contain messages from when the user explicitly disabled SD logging.
    LogIo io = file->io;
    log_file_init(file, &runtime_log, &io, false, ms());
    if (!log_file_rotate_config(file, limit, keep, FIRMFTP_BUILD_ID)) {
      platform_fault("LOG_ROTATION_CONFIG");
    }
    file->enabled = true;
  } else if (!file->failed) {
    // Let the current operation finish. The writer syncs, closes and applies
    // both limits together before preflighting the next chain of renames.
    file->next_keep =
        (keep != file->keep_files || limit != file->max_bytes) ? keep : 0;
    file->next_limit = limit;
  }
}

void log_native_emergency(const char *reason) {
  emergency = true;
  emergency_reason = reason;
}

void log_native_sd_removed(void) {
  media_lost = true;
  if (configured) {
    file->failed = true;
  }
}

void log_native_poll(void) {
  settings_poll_native();
  if (settings_busy_native()) {
    return;
  }
  if (media_lost) {
    // A log probe normally chains OPEN -> READ -> CLOSE in poll(). Discard
    // only the outstanding result, after PXI returns its buffer ownership.
    uint32_t result;
    if (configured && file->pending && PXI_pollCmd(&result)) {
      file->pending = false;
      probe_state = LOG_PROBE_IDLE;
    }
    return;
  }
  if (configured && service && (!emergency || file->pending)) {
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
  while (settings_busy_native() || (configured && file->pending)) {
    settings_poll_native();
    if (settings_busy_native()) {
      if (pump_ui) {
        (void)pump_ui();
      }
      continue;
    }
    if (!configured) {
      // A screenshot of a configuration error can predate the file logger.
      continue;
    }
    // tick normally may schedule a successor: suppress begin until drained.
    if (pump_ui) {
      (void)pump_ui();
    }
    if (media_lost) {
      log_native_poll();
      continue;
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
  if (media_lost || !configured || !file->enabled || file->finished ||
      (emergency && !finish)) {
    return;
  }
  if (finish && !emergency) {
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
    if (media_lost || (emergency && !finish)) {
      log_native_pause();
      return;
    }
    uint32_t now = ms();
    // FTP has drained. Let the normal flush free a batch if necessary so
    // this final line never invokes the logger's blocking backpressure path.
    // Closing seals the queue and prevents another marker on later polls.
    if (finish && emergency && !file->closing &&
        file->queued - file->cursor <= LOG_QUEUE - LOG_BATCH) {
      event_log(&runtime_log,
                LOG_WARN,
                "shutdown",
                "Emergency shutdown (%s)",
                emergency_reason ? emergency_reason : "unknown cause");
      log_file_finish(file);
    }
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
  if (emergency) {
    return;
  }
  uint32_t now = ms();
  bool input = keys & (KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT);
  if (!input && (uint32_t)(now - redraw) < 250) {
    return;
  }
  // Check configuration before touching the file owner.
  LogDisplayStatus display_status = {
      .display_level = runtime_log.level,
      .file_level = runtime_log.file_level,
      .file_state = !configured    ? LOG_DISPLAY_FILE_DISABLED
                    : file->failed ? LOG_DISPLAY_FILE_ERROR
                    : (!file->enabled || disabled_by_user)
                        ? LOG_DISPLAY_FILE_DISABLED
                    : file->finished ? LOG_DISPLAY_FILE_CLOSED
                                     : LOG_DISPLAY_FILE_ENABLED};
  if (!input && last_sequence == runtime_log.next &&
      display_status.display_level == last_status.display_level &&
      display_status.file_level == last_status.file_level &&
      display_status.file_state == last_status.file_state) {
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
    scroll += visible_rows;
  }
  if (keys & KEY_DDOWN) {
    scroll = scroll ? scroll - 1 : 0;
  }
  if (keys & KEY_DRIGHT) {
    scroll = 0;
  }
  size_t maximum = total > visible_rows ? total - visible_rows : 0;
  if (scroll > maximum) {
    scroll = maximum;
  }
  redraw = now;
  last_sequence = runtime_log.next;
  last_status = display_status;
  event_log_view_levels(&runtime_log,
                        scroll,
                        visible_rows,
                        LOG_COLUMNS,
                        &view[0][0],
                        LOG_COLUMNS + 1,
                        view_levels);
  if (display_rows) {
    display_rows(&display_status, view, view_levels, visible_rows, scroll != 0);
    return;
  }
}
