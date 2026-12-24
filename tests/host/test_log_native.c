// Actual native log/PXI binding and FTP storage share one fake controller.
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "../../source/arm11/log_native.c"
#include "ftp.h"
#include "update_native.h"
#include "screenshot.h"

static uint32_t clock_ms;
static bool pending;
static bool log_owner;
static u32 command;
static bool corrupt_probe;
static bool short_probe;
static bool defer_completion;
static u32 failed_command;
static u32 injected_error;
static bool checking, files[LOG_FILE_MAX_COUNT];
static unsigned active_slot;
static unsigned checks;
static unsigned slot_of(const char *p) {
  unsigned slot = 0;
  if (strcmp(p, "sdmc:/3ds/firmftp/events.log")) {
    assert(sscanf(p, "sdmc:/3ds/firmftp/events.%u.log", &slot) == 1 &&
           slot < LOG_FILE_MAX_COUNT);
  }
  return slot;
}

static size_t written;
static unsigned log_writes;
static unsigned ftp_jobs;
static unsigned graphical_draws;
static size_t graphical_rows;
static bool graphical_history;
static LogDisplayStatus graphical_status;
static void graphical_display(const LogDisplayStatus *status,
                              const char rows[][LOG_COLUMNS + 1],
                              const LogLevel *levels,
                              size_t row_count,
                              bool history) {
  assert(rows == (const char (*)[LOG_COLUMNS + 1]) view);
  assert(levels == view_levels);
  assert(row_count <= LOG_ROWS);
  ++graphical_draws;
  graphical_rows = row_count;
  graphical_history = history;
  graphical_status = *status;
}
uint32_t platform_ticks(void) {
  return clock_ms;
}

uint32_t platform_ticks_per_ms(void) {
  return 1;
}

void platform_fault(const char *s) {
  fprintf(stderr, "FAULT %s\n", s);
  abort();
}

void cleanDCacheRange(const void *p, size_t n) {
  (void)p;
  (void)n;
}

void wifi_secret_clear(void *p, size_t n) {
  memset(p, 0, n);
}

Result fStat(const char *p, FILINFO *out) {
  assert(!pending);
  assert(!strcmp(p, "sdmc:/"));
  memset(out, 0, sizeof(*out));
  out->fattrib = AM_DIR;
  strcpy(out->fname, "ftp");
  return 0;
}

bool PXI_beginCmd(u32 cmd, const u32 *args, u32 words) {
  if (pending) {
    return false;
  }
  assert(words > 0);
  pending = true;
  command = cmd;
  if (cmd == IPC_CMD9_SCREENSHOT_SAVE) {
    assert(words == 2 && args[1] == 63 && !(args[0] & 31));
    return true;
  }
  if (cmd == IPC_CMD9_SETTINGS_SAVE) {
    assert(words == 4 && args[1] == sizeof(SettingsRequest) && args[3] == 32);
    assert(!(args[0] & 31) && !(args[2] & 31));
    return true;
  }
  if (cmd == IPC_CMD9_UPDATE_PATH) {
    assert(words == 2 && args[1] == UPDATE_PATH_MAX && !(args[0] & 31));
    return true;
  }
  if (cmd == IPC_CMD9_UPDATE_INSTALL || cmd == IPC_CMD9_UPDATE_FALLBACK) {
    assert(words == 6 && args[1] == sizeof(UpdateManifest) && args[3] == 512 &&
           args[5] == 32);
    assert(!(args[0] & 31) && !(args[2] & 31) && !(args[4] & 31));
    return true;
  }
  log_owner = cmd != IPC_CMD9_FSTAT;
  if (log_owner) {
    // Independent literal wire checks: do not decode with the production
    // helpers, which could otherwise hide a sender/receiver layout mismatch.
    if (cmd == IPC_CMD9_FOPEN) {
      assert(words == 5 && args[0] == (u32)path && args[1] == 112 &&
             args[2] == (u32)handle && args[3] == 32);
      assert(args[4] == FA_READ || args[4] == (FA_WRITE | FA_CREATE_NEW));
      handle[0] = 32;
      checking = args[4] == FA_READ;
      active_slot = slot_of(path);
      if (checking) {
        ++checks;
      } else {
        assert(!files[active_slot]);
        files[active_slot] = true;
      }
    } else if (cmd == IPC_CMD9_FWRITE) {
      assert(words == 5 && args[0] == (u32)batch && args[2] == (u32)count &&
             args[3] == 32 && args[4] == 32);
      assert(args[1] <= sizeof(batch));
      written = args[1];
      ++log_writes;
    } else if (cmd == IPC_CMD9_FREAD) {
      assert(words == 5 && args[0] == (u32)batch &&
             args[1] == sizeof(LOG_FILE_MAGIC) - 1 && args[2] == (u32)count &&
             args[3] == 32 && args[4] == 32);
    } else if (cmd == IPC_CMD9_FUNLINK) {
      assert(words == 2 && args[0] == (u32)path && args[1] == 112);
      unsigned s = slot_of(path);
      assert(files[s]);
      files[s] = false;
    } else if (cmd == IPC_CMD9_FRENAME) {
      assert(words == 4 && args[0] == (u32)path && args[1] == 112 &&
             args[2] == (u32)rename_path && args[3] == 112);
      unsigned a = slot_of(path), b = slot_of(rename_path);
      assert(files[a] && !files[b] && b == a + 1);
      files[b] = true;
      files[a] = false;
    } else {
      assert(words == 1 && (cmd == IPC_CMD9_FSYNC || cmd == IPC_CMD9_FCLOSE) &&
             args[0] == 32);
    }
  } else {
    ++ftp_jobs;
  }
  return true;
}

bool PXI_pollCmd(u32 *result) {
  assert(pending);
  if (defer_completion) {
    defer_completion = false;
    return false;
  }
  pending = false;
  *result = log_owner
                ? (command == IPC_CMD9_FOPEN && checking && !files[active_slot]
                       ? RES_FR_NO_FILE
                       : 0)
                : RES_FR_NO_FILE;
  if (command == IPC_CMD9_SCREENSHOT_SAVE ||
      command == IPC_CMD9_SETTINGS_SAVE || command == IPC_CMD9_UPDATE_PATH ||
      command == IPC_CMD9_UPDATE_INSTALL ||
      command == IPC_CMD9_UPDATE_FALLBACK) {
    *result = 0;
  }
  if (command == failed_command) {
    *result = injected_error;
  }
  if (command == IPC_CMD9_FWRITE) {
    count[0] = (u32)written;
  }
  if (command == IPC_CMD9_FREAD) {
    memcpy(batch, LOG_FILE_MAGIC, sizeof(LOG_FILE_MAGIC) - 1);
    if (corrupt_probe) {
      batch[0] = '!';
    }
    count[0] = sizeof(LOG_FILE_MAGIC) - (short_probe ? 2 : 1);
  }
  return true;
}

extern uint8_t test_work[4096];
#ifdef __APPLE__
__asm__(
    ".data\n.p2align 5\n.globl _test_work\n_test_work:\n.globl "
    "___ftp_work_start\n___ftp_work_start:\n.space 4096\n.globl "
    "___ftp_work_end\n___ftp_work_end:\n.text\n");
#else
__asm__(
    ".data\n.p2align 5\n.globl test_work\ntest_work:\n.globl "
    "__ftp_work_start\n__ftp_work_start:\n.space 4096\n.globl "
    "__ftp_work_end\n__ftp_work_end:\n.text\n");
#endif
static bool ui(void) {
  ++clock_ms;
  return false;
}

static void test_probe_failures(void) {
  // Rotation must finish the close even after a short read, bad header or I/O
  // error. A pending PXI reply must not become a completed logical CHECK.
  const struct {
    u32 command;
    u32 error;
    bool short_read;
    bool corrupt;
    int expected_error;
    size_t expected_present;
  } cases[] = {
      {IPC_CMD9_FOPEN, RES_FR_DENIED, false, false, RES_FR_DENIED, 0},
      {IPC_CMD9_FREAD, RES_FR_DISK_ERR, false, false, RES_FR_DISK_ERR, 0},
      {0, 0, true, false, -4, 0},
      {0, 0, false, true, -4, 0},
      {IPC_CMD9_FCLOSE, RES_FR_DISK_ERR, false, false, RES_FR_DISK_ERR, 1},
      {IPC_CMD9_FCLOSE, RES_FR_DISK_ERR, true, false, RES_FR_DISK_ERR, 0},
      {0, 0, false, false, 0, 1},
  };
  for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    failed_command = cases[i].command;
    injected_error = cases[i].error;
    short_probe = cases[i].short_read;
    corrupt_probe = cases[i].corrupt;
    files[31] = true;
    assert(begin(NULL, LOG_CHECK, 31, NULL, 0));
    const u32 expected_commands[] = {
        IPC_CMD9_FOPEN, IPC_CMD9_FREAD, IPC_CMD9_FCLOSE};
    unsigned steps = failed_command == IPC_CMD9_FOPEN ? 1 : 3;
    int error = -99;
    size_t bytes = 99;
    for (unsigned step = 0; step < steps; ++step) {
      assert(pending && command == expected_commands[step]);
      defer_completion = true;
      assert(!poll(NULL, &error, &bytes));
      assert(pending && command == expected_commands[step] && error == -99 &&
             bytes == 99);
      bool finished = poll(NULL, &error, &bytes);
      assert(finished == (step + 1 == steps));
    }
    assert(!pending && files[31] && error == cases[i].expected_error &&
           bytes == cases[i].expected_present);
  }
  failed_command = 0;
  injected_error = 0;
  short_probe = false;
  corrupt_probe = false;
}

int main(void) {
  FtpConfig c = {.root = "sd:/ftp/",
                 .user = "test",
                 .password = "not-private",
                 .sessions = 32};
  assert(ftp_native_load(&c, NULL));
  log_native_init(ui);
  log_native_display(graphical_display, LOG_ROWS);
  // Exercise tiny-file rotation with the release FIFO. For the multi-MiB
  // diagnostic FIFO use the normal 1 MiB files: hundreds of 4 KiB rotations
  // deliberately exceed the unchanged 30-second shutdown drain budget.
  size_t rotation_bytes = LOG_QUEUE > 65536 ? LOG_FILE_DEFAULT_BYTES : 4096;
  log_native_configure(
      LOG_DEBUG, LOG_DEBUG, true, LOG_SCROLLBACK_MIN, rotation_bytes, 8);
  log_native_resume();
  event_log(&runtime_log, LOG_INFO, "test", "boot message");
  log_native_poll();
  assert(pending && log_owner);
  const FtpIo *ftp = ftp_native_storage(0);
  assert(!ftp->begin(ftp->fs_ctx, FTP_STAT, "/sample"));
  log_native_pause();
  assert(!pending);
  assert(ftp->begin(ftp->fs_ctx, FTP_STAT, "/sample"));
  assert(pending && !log_owner);
  log_native_resume();
  log_native_poll();
  assert(pending && !log_owner); /* Logger cannot poll FTP's completion. */
  FtpFsResult out;
  assert(ftp->poll(ftp->fs_ctx, &out));
  assert(out.error == FTP_UPLOAD_MISSING);
  for (unsigned i = 0; i < 100; ++i) {
    clock_ms += 100;
    event_log(&runtime_log, LOG_INFO, "test", "event %u", i);
    log_native_poll();
    if (ftp->begin(ftp->fs_ctx, FTP_STAT, "/sample")) {
      assert(!log_owner);
      assert(ftp->poll(ftp->fs_ctx, &out));
    }
  }
  log_native_pause();
  assert(!pending && log_writes && ftp_jobs > 1);
  uint64_t before = runtime_log.next;
  assert(ftp_native_load(&c, NULL));
  assert(runtime_log.next == before);
  clock_ms += 300;
  log_native_tick(KEY_DLEFT);
  assert(graphical_draws && scroll);
  log_native_tick(KEY_DRIGHT);
  assert(!scroll);
  // File-only DEBUG traffic must not redraw or evict the display, including
  // while the viewer is scrolled away from the live tail.
  event_log_levels(&runtime_log, LOG_INFO, LOG_DEBUG);
  log_native_tick(KEY_DUP);
  uint64_t seq = runtime_log.next, rows = runtime_log.rows_added;
  unsigned old_draws = graphical_draws;
  size_t old_scroll = scroll, old_used = runtime_log.used;
  uint64_t queued = file->queued;
  for (unsigned i = 0; i < 200; ++i) {
    event_log(&runtime_log, LOG_DEBUG, "file only", "detail %u", i);
  }
  clock_ms += 300;
  log_native_tick(0);
  assert(runtime_log.next == seq && runtime_log.rows_added == rows &&
         runtime_log.used == old_used);
  assert(graphical_draws == old_draws && scroll == old_scroll &&
         file->queued > queued);
  log_native_tick(KEY_DRIGHT);
  // Single-row motion, including within wrapped entries and new-tail anchoring.
  event_log(&runtime_log, LOG_INFO, "test", "%0200u", 1u);
  clock_ms += 300;
  log_native_tick(0);
  char saved[sizeof(view)];
  memcpy(saved, view, sizeof(view));
  log_native_tick(KEY_DUP);
  assert(scroll == 1);
  assert(!memcmp(view[1], saved, 21 * sizeof(view[0])));
  log_native_tick(KEY_DDOWN);
  assert(scroll == 0 && !memcmp(view, saved, sizeof(view)));
  log_native_tick(KEY_DUP);
  memcpy(saved, view, sizeof(view));
  event_log(&runtime_log, LOG_INFO, "test", "new tail");
  clock_ms += 300;
  log_native_tick(0);
  assert(!memcmp(view, saved, sizeof(view)));
  log_native_tick(KEY_DDOWN);
  log_native_tick(KEY_DDOWN);
  assert(!scroll);
  // Hold-to-repeat uses single rendered rows, including wrapped entries.
  log_native_input(KEY_DUP, KEY_DUP);
  assert(scroll == 1);
  clock_ms += 399;
  log_native_input(KEY_DUP, 0);
  assert(scroll == 1);
  ++clock_ms;
  log_native_input(KEY_DUP, 0);
  assert(scroll == 2);
  clock_ms += 74;
  log_native_input(KEY_DUP, 0);
  assert(scroll == 2);
  ++clock_ms;
  log_native_input(KEY_DUP, 0);
  assert(scroll == 3);
  clock_ms += 1000;
  log_native_input(KEY_DUP, 0);
  assert(scroll == 4); /* No burst. */
  log_native_input(0, 0);
  clock_ms += 500;
  log_native_input(0, 0);
  assert(scroll == 4);
  memcpy(saved, view, sizeof(view));
  log_native_input(KEY_DDOWN, KEY_DDOWN);
  assert(scroll == 3);
  assert(!memcmp(view, saved + sizeof(view[0]), 21 * sizeof(view[0])));
  clock_ms += 400;
  log_native_input(KEY_DDOWN, 0);
  assert(scroll == 2);
  clock_ms += 75;
  log_native_input(KEY_DDOWN, 0);
  assert(scroll == 1);
  log_native_input(KEY_DUP | KEY_DDOWN, KEY_DUP);
  assert(scroll == 1);
  clock_ms += 500;
  log_native_input(KEY_DUP | KEY_DDOWN, 0);
  assert(scroll == 1);
  log_native_input(KEY_DDOWN, 0);
  assert(!scroll); /* Direction resumes immediately. */
  clock_ms += 400;
  log_native_input(KEY_DDOWN, 0);
  assert(!scroll); /* Live clamp. */
  log_native_input(0, 0);
  clock_ms = UINT32_MAX - 199;
  log_native_input(KEY_DUP, KEY_DUP);
  assert(scroll == 1);
  clock_ms += 399;
  log_native_input(KEY_DUP, 0);
  assert(scroll == 1);
  ++clock_ms;
  log_native_input(KEY_DUP, 0);
  assert(scroll == 2); /* Timer wrap. */
  log_native_input(KEY_DRIGHT, KEY_DRIGHT);
  assert(!scroll);
  // The LVGL viewport changes only page height, not wrapping or ring ownership.
  log_native_display(graphical_display, 19);
  old_draws = graphical_draws;
  log_native_tick(0);
  assert(graphical_draws && graphical_rows == 19 && !graphical_history);
  assert(graphical_draws > old_draws);
  memcpy(saved, view, sizeof(view));
  log_native_tick(KEY_DUP);
  assert(scroll == 1 && graphical_history);
  assert(!memcmp(view[1], saved, 18 * sizeof(view[0])));
  log_native_tick(KEY_DDOWN);
  assert(!scroll && !memcmp(view, saved, 19 * sizeof(view[0])));
  log_native_tick(KEY_DUP);
  memcpy(saved, view, sizeof(view));
  event_log(&runtime_log, LOG_INFO, "test", "graphical new tail");
  clock_ms += 300;
  log_native_tick(0);
  assert(!memcmp(view, saved, 19 * sizeof(view[0])));
  log_native_tick(KEY_DRIGHT);
  log_native_tick(KEY_DLEFT);
  assert(scroll == 19);
  log_native_tick(KEY_DRIGHT);
  assert(!scroll);
  // Header-only changes must not need a new ring entry to become visible.
  uint64_t unchanged_sequence = runtime_log.next;
  file->enabled = false;
  clock_ms += 300;
  log_native_tick(0);
  assert(runtime_log.next == unchanged_sequence);
  assert(graphical_status.file_state == LOG_DISPLAY_FILE_DISABLED);
  uint64_t unchanged_queue = file->queued;
  unsigned old_graphical_draws = graphical_draws;
  event_log(&runtime_log, LOG_INFO, "test", "display without file logging");
  clock_ms += 300;
  log_native_tick(0);
  assert(graphical_draws > old_graphical_draws &&
         file->queued == unchanged_queue);
  file->enabled = true;
  bool was_failed = file->failed;
  bool was_finished = file->finished;
  LogLevel old_display_level = runtime_log.level;
  LogLevel old_file_level = runtime_log.file_level;
  file->failed = false;
  file->finished = false;
  event_log_levels(&runtime_log, LOG_WARN, LOG_DEBUG);
  clock_ms += 300;
  log_native_tick(0);
  assert(graphical_status.display_level == LOG_WARN);
  assert(graphical_status.file_level == LOG_DEBUG);
  assert(graphical_status.file_state == LOG_DISPLAY_FILE_ENABLED);
  unchanged_sequence = runtime_log.next;
  file->finished = true;
  clock_ms += 300;
  log_native_tick(0);
  assert(graphical_status.file_state == LOG_DISPLAY_FILE_CLOSED);
  file->failed = true;
  clock_ms += 300;
  log_native_tick(0);
  assert(graphical_status.file_state == LOG_DISPLAY_FILE_ERROR);
  assert(runtime_log.next == unchanged_sequence);
  file->failed = was_failed;
  file->finished = was_finished;
  event_log_levels(&runtime_log, old_display_level, old_file_level);
  old_draws = graphical_draws;
  log_native_display(NULL, 0);
  log_native_tick(0);
  assert(visible_rows == LOG_ROWS && graphical_draws == old_draws);
  log_native_display(graphical_display, LOG_ROWS);
  // Actual viewer must show manual DEBUG records after they replace every old
  // INFO line. With one-byte enums the old metadata flag silently disappeared.
  event_log_level(&runtime_log, LOG_INFO);
  assert(event_log_diagnostics_begin(&runtime_log, true));
  for (unsigned i = 0; i < 200; ++i) {
    event_log(&runtime_log, LOG_DEBUG, "details", "snapshot row %03u", i);
  }
  event_log_diagnostics_end(&runtime_log);
  clock_ms += 300;
  log_native_tick(0);
  assert(strstr(view[21], "snapshot row 199") &&
         strstr(view[0], "snapshot row 178"));
  log_native_input(KEY_DUP, KEY_DUP);
  assert(strstr(view[21], "snapshot row 198"));
  log_native_input(KEY_DDOWN, KEY_DDOWN);
  assert(strstr(view[21], "snapshot row 199"));
  // A giant entry arrives with FTP owning PXI: latch completion, stream full
  // file bytes, and return that exact result later through FTP's normal poll.
  log_native_pause();
  assert(ftp->begin(ftp->fs_ctx, FTP_STAT, "/sample"));
  static char huge[LOG_QUEUE + 36001];
  memset(huge, 'q', sizeof(huge) - 1);
  event_log(&runtime_log, LOG_ERROR, "test", "%s", huge);
  assert(ftp->poll(ftp->fs_ctx, &out) && out.error == FTP_UPLOAD_MISSING);
  log_native_pause();
  SettingsValues settings_values = {.brightness = 0.4f,
                                    .passive_first = 50010,
                                    .passive_last = 50073,
                                    .display_level = 2,
                                    .file_level = 3,
                                    .port = 2121,
                                    .mdns_hostname = "firmftp",
                                    .log_file_max_bytes = 1048576,
                                    .log_keep_files = 8,
                                    .write_protect = 1,
                                    .max_sessions = 4,
                                    .scrollback_bytes = 196608};
  log_native_resume();
  assert(settings_submit_native(&settings_values));
  assert(settings_busy_native() && log_native_storage_busy());
  assert(!settings_submit_native(&settings_values));
  defer_completion = true;
  log_native_poll();
  assert(settings_busy_native());
  log_native_pause();  // Shutdown/recovery must drain this owner as well.
  assert(!settings_busy_native());
  uint32_t saved_result = 99;
  assert(settings_result_native(&saved_result) && !saved_result);
  assert(!settings_result_native(&saved_result));
  log_native_resume();
  assert(settings_submit_native(&settings_values));
  failed_command = IPC_CMD9_SETTINGS_SAVE;
  injected_error = RES_FR_LOCKED;
  log_native_poll();
  assert(settings_result_native(&saved_result) &&
         saved_result == RES_FR_LOCKED);
  failed_command = 0;
  log_native_pause();
  log_native_resume();
  uint8_t *png = aligned_alloc(32, 64);
  assert(png && !screenshot_submit_native(png + 1, 63));
  assert(screenshot_submit_native(png, 63));
  assert(!settings_submit_native(&settings_values) &&
         !update_path_submit_native());
  defer_completion = true;
  log_native_pause();
  assert(!pending && !settings_result_native(&saved_result) &&
         !update_result_native(&saved_result));
  assert(screenshot_result_native(&saved_result) && !saved_result);
  assert(!screenshot_result_native(&saved_result));
  // The updater borrows the existing settings owner. Completions must reach
  // the correct caller, and shutdown drains accepted install buffers.
  log_native_pause();
  log_native_resume();
  assert(update_path_submit_native());
  assert(update_busy_native() && log_native_storage_busy());
  assert(!settings_submit_native(&settings_values));
  assert(!update_path_submit_native());
  log_native_poll();
  assert(!settings_result_native(&saved_result));
  assert(!settings_submit_native(&settings_values));
  assert(update_result_native(&saved_result) && !saved_result);
  assert(!update_result_native(&saved_result));
  log_native_pause();
  log_native_resume();
  alignas(32) uint8_t update_image[512] = {0};
  UpdateManifest update_manifest = {.size = sizeof(update_image)};
  assert(update_submit_native(
      update_image, sizeof(update_image), &update_manifest, false));
  assert(!update_path_submit_native());
  defer_completion = true;
  log_native_poll();
  assert(update_busy_native());
  log_native_pause();
  assert(!update_busy_native());
  assert(!settings_result_native(&saved_result));
  assert(update_result_native(&saved_result) && !saved_result);
  log_native_resume();
  assert(update_submit_native(
      update_image, sizeof(update_image), &update_manifest, true));
  assert(command == IPC_CMD9_UPDATE_FALLBACK);
  update_poll_native();
  assert(update_result_native(&saved_result) && !saved_result);
  log_native_resume();
  log_native_flush(true);
  assert(file->finished && !file->failed && !pending &&
         checks > LOG_FILE_MAX_COUNT);
  // Re-enable without replaying the display history or dropping the old
  // ring on a failed save. Switch retention during a pending probe.
  assert(log_native_prepare(LOG_SCROLLBACK_DEFAULT, false));
  log_native_cancel();
  assert(runtime_log.capacity == LOG_SCROLLBACK_MIN);
  assert(log_native_prepare(LOG_SCROLLBACK_DEFAULT, true));
  log_native_apply(LOG_SCROLLBACK_DEFAULT, true, rotation_bytes, 8);
  assert(runtime_log.capacity == LOG_SCROLLBACK_DEFAULT && !file->queued);
  log_native_resume();
  log_native_poll();
  assert(file->pending);
  log_native_apply(LOG_SCROLLBACK_DEFAULT, true, rotation_bytes, 2);
  event_log(&runtime_log, LOG_INFO, "test", "after retention change");
  log_native_apply(LOG_SCROLLBACK_DEFAULT, false, rotation_bytes, 2);
  assert(!log_native_prepare(LOG_SCROLLBACK_DEFAULT, true));
  for (unsigned i = 0; i < 500 && !file->finished; ++i) {
    ++clock_ms;
    log_native_poll();
  }
  assert(file->finished && !file->failed && file->keep_files == 2);
  assert(file->cursor == file->queued && file->synced_cursor == file->queued);
  // A foreign file is checked and closed, never scheduled for deletion.
  files[31] = true;
  corrupt_probe = true;
  assert(begin(NULL, LOG_CHECK, 31, NULL, 0));
  int error = 0;
  size_t bytes = 0;
  assert(!poll(NULL, &error, &bytes) && pending);
  assert(!poll(NULL, &error, &bytes) && pending);
  assert(poll(NULL, &error, &bytes) && error == -4 && !pending);
  assert(files[31]);
  test_probe_failures();
  // A forced cutoff leaves the accepted probe intact and gives FTP the
  // next slot. Only the terminal flush may resume writing the queued log.
  log_native_apply(LOG_SCROLLBACK_DEFAULT, true, LOG_FILE_MAX_BYTES, 2);
  log_native_resume();
  event_log(&runtime_log, LOG_INFO, "test", "before emergency");
  uint64_t before_emergency = file->queued;
  log_native_poll();
  assert(pending && file->pending && file->queued);
  log_native_emergency("POWER held");
  defer_completion = true;
  log_native_poll();
  assert(pending && file->pending);
  for (unsigned i = 0; i < 5; ++i) {
    log_native_poll();
  }
  assert(!pending && !file->pending && !file->cursor);
  assert(ftp->begin(ftp->fs_ctx, FTP_STAT, "/sample"));
  assert(ftp->poll(ftp->fs_ctx, &out) && !pending);
  log_native_flush(false);
  assert(!pending && !file->cursor && file->queued == before_emergency);
  // Even a full FIFO can append one warning once the first batch drains.
  // Disable the synchronous backpressure hook so an early append fails.
  memset(file->queue + file->queued, 'x', LOG_QUEUE - file->queued);
  file->queued = LOG_QUEUE;
  file->io.drain = NULL;
  event_log_levels(&runtime_log, LOG_ERROR, LOG_WARN);
  log_native_flush(true);
  assert(!pending && file->finished && !file->failed);
  assert(file->cursor == file->queued && file->synced_cursor == file->queued);
  const char marker[] = "[W] shutdown: Emergency shutdown (POWER held)\n";
  assert(written < sizeof(batch) && file->queued == LOG_QUEUE + written);
  batch[written] = '\0';
  const char *warning = strstr(batch, marker);
  assert(warning && !warning[sizeof(marker) - 1]);
  assert(strchr(batch, '\n') == batch + written - 1);

  // With the ordinary INFO threshold, even an otherwise empty file gets
  // the warning. Repeated calls cannot append a second line.
  log_native_apply(LOG_SCROLLBACK_DEFAULT, true, rotation_bytes, 2);
  event_log_level(&runtime_log, LOG_INFO);
  log_native_flush(true);
  assert(file->finished && !file->failed && file->synced_cursor == written);
  assert(written < sizeof(batch) && file->queued == written);
  batch[written] = '\0';
  assert(strstr(batch, marker));
  uint64_t sealed = file->queued;
  log_native_flush(true);
  assert(!pending && file->queued == sealed);

  // An ERROR-only file filter must still close without a warning.
  log_native_apply(LOG_SCROLLBACK_DEFAULT, true, rotation_bytes, 2);
  event_log_levels(&runtime_log, LOG_DEBUG, LOG_ERROR);
  log_native_flush(true);
  assert(file->finished && !file->failed && !file->queued && !pending);
  // A pending probe normally submits READ or CLOSE as soon as OPEN completes.
  // After removal only the accepted reply may be collected, even at shutdown.
  emergency = false;
  log_native_apply(LOG_SCROLLBACK_DEFAULT, true, rotation_bytes, 2);
  log_native_resume();
  log_native_poll();
  assert(file->pending && pending && probe_state == LOG_PROBE_OPEN_PENDING);
  defer_completion = true;
  log_native_sd_removed();
  log_native_poll();
  assert(file->pending && pending && !log_native_storage_window());
  log_native_pause();
  assert(!file->pending && !pending && file->failed &&
         probe_state == LOG_PROBE_IDLE);
  log_native_flush(true);
  assert(!pending && command == IPC_CMD9_FOPEN);
  puts(
      "Native log: actual shared PXI contention, stable IPC buffers, periodic "
      "progress, reload preservation, screen selection/scroll and close PASS");
}

Result fOpenDir(DHandle *h, const char *p) {
  (void)p;
  *h = 1;
  return 0;
}

Result fReadDir(DHandle h, FILINFO *i, u32 n, u32 *count) {
  (void)h;
  (void)n;
  *count = 1;
  strcpy(i->fname, "ftp");
  i->fattrib = AM_DIR;
  return 0;
}

Result fCloseDir(DHandle h) {
  (void)h;
  return 0;
}

bool clock_native_utc(int64_t *seconds) {
  *seconds = 1792072800;
  return true;
}
