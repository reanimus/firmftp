/* SPDX-License-Identifier: GPL-3.0-only */
#include "../../source/event_log.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef LOG_TEST_SHORT_ENUMS
_Static_assert(sizeof(LogLevel) == 1,
               "Exercise the target's one-byte log level enum");
#endif
static EventLog log;
typedef struct {
  bool busy;
  bool pending;
  bool stall;
  LogOp op;
  size_t n;
  unsigned opens;
  unsigned writes;
  unsigned syncs;
  unsigned closes;
  unsigned exists;
  unsigned timeouts;
  int fail;
  bool short_write;
  char staging[LOG_BATCH], disk[300000];
  size_t size;
} Fake;

static bool begin(
    void *ctx, LogOp op, unsigned slot, const char *data, size_t n) {
  Fake *f = ctx;
  if (f->busy) {
    return false;
  }
  assert(!f->pending);
  f->pending = true;
  f->op = op;
  f->n = n;
  if (op == LOG_OPEN) {
    assert(slot == f->opens);
    ++f->opens;
  }
  if (op == LOG_WRITE) {
    assert(n <= LOG_BATCH);
    memcpy(f->staging, data, n);
    ++f->writes;
  }
  if (op == LOG_SYNC) {
    ++f->syncs;
  }
  if (op == LOG_CLOSE) {
    ++f->closes;
  }
  return true;
}

static bool poll(void *ctx, int *error, size_t *n) {
  Fake *f = ctx;
  assert(f->pending);
  if (f->stall) {
    return false;
  }
  f->pending = false;
  *error = 0;
  *n = 0;
  if (f->op == LOG_OPEN && f->exists) {
    --f->exists;
    *error = 8;
    return true;
  }
  if (f->fail == (int)f->op + 1) {
    *error = 7;
    return true;
  }
  if (f->op == LOG_WRITE) {
    *n = f->short_write ? f->n - 1 : f->n;
    assert(f->size + *n < sizeof(f->disk));
    memcpy(f->disk + f->size, f->staging, *n);
    f->size += *n;
    f->disk[f->size] = 0;
  }
  return true;
}

static void timeout(void *ctx) {
  ++((Fake *)ctx)->timeouts;
}

static char history[LOG_SCROLLBACK_MIN];
static LogFile f;
static uint32_t clock_ms;
static bool drain(void *ctx) {
  Fake *fake = ctx;
  uint64_t before = f.cursor;
  for (unsigned i = 0; i < 10 && f.cursor == before && !f.failed; ++i) {
    log_file_tick(&f, ++clock_ms, true);
  }
  return !fake->busy && !f.failed;
}

static void init_file(Fake *fake, bool enabled) {
  LogIo io = {fake, begin, poll, timeout, 8, drain};
  log_file_init(&f, &log, &io, enabled, 0);
}

static void reset(void) {
  event_log_init(&log, 0, history, sizeof(history));
}

static void finish(void) {
  log_file_finish(&f);
  for (unsigned i = 0; i < 5000 && !f.finished; ++i) {
    log_file_tick(&f, 6000 + i, true);
  }
  assert(f.finished && !f.pending);
}

static char page[LOG_ROWS][LOG_COLUMNS + 1];
static void view(size_t offset) {
  event_log_view(
      &log, offset, LOG_ROWS, LOG_COLUMNS, &page[0][0], LOG_COLUMNS + 1);
}

// Exercise the private reservation contract as well as public streaming below.
// An impossible request must not evict history or alter its backing bytes.
static void reservation_bounds(void) {
  reset();
  event_log(&log, LOG_INFO, "test", "retained");
  EventLog before = log;
  char bytes[sizeof(history)];
  memcpy(bytes, history, sizeof(bytes));
  const size_t invalid[] = {0, LOG_HEADER - 1, sizeof(history) + 1, SIZE_MAX};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
    assert(reserve_record(&log, invalid[i], LOG_INFO) == SIZE_MAX);
    assert(!memcmp(&log, &before, sizeof(log)));
    assert(!memcmp(history, bytes, sizeof(bytes)));
  }
  // A whole-capacity reservation evicts complete records, including when its
  // header wraps. The smallest reservation is a streamed record's header.
  log.start = log.end = log.capacity - 3;
  log.used = 0;
  event_log(&log, LOG_INFO, "test", "wrapped");
  size_t position = reserve_record(&log, log.capacity, LOG_INFO);
  assert(position < log.capacity && !log.used && log.start == position);
  uint32_t flags;
  assert(read_record_header(&log, position, &flags) == log.capacity);
  assert(flags == LOG_INFO);
  assert(reserve_record(&log, LOG_HEADER, LOG_DEBUG) == position);
  assert(read_record_header(&log, position, &flags) == LOG_HEADER);
  assert(flags == LOG_DEBUG);
}

// With display tags hidden a screen row drops "[I]" and reports its level
// instead, while the file keeps the tag: for live entries, for early entries
// replayed from the display ring, and for the formatter's own failure line.
static void hidden_display_tags(void) {
  static Fake fake;
  memset(&fake, 0, sizeof(fake));
  reset();
  event_log_display_tags(&log, false);
  event_log_levels(&log, LOG_DEBUG, LOG_DEBUG);
  event_log(&log, LOG_WARN, "boot", "early");  // Before the file attaches.
  init_file(&fake, true);
  event_log(&log, LOG_ERROR, "power", "failed");
  event_log(&log, LOG_INFO, "net", "two\nlines");
  char wide[2 * LOG_COLUMNS];
  memset(wide, 'w', sizeof(wide) - 1);
  wide[sizeof(wide) - 1] = 0;
  event_log(&log, LOG_DEBUG, "state", "%s", wide);
  formatter_failure(&log);
  // The stamp is longer than twelve bytes after a million seconds.
  event_log_time(&log, 1234567890ull);
  event_log(&log, LOG_INFO, "net", "late");

  LogLevel levels[LOG_ROWS];
  event_log_view_levels(
      &log, 0, LOG_ROWS, LOG_COLUMNS, &page[0][0], LOG_COLUMNS + 1, levels);
  // Nine rows: the wide entry wraps over three, all reported as DEBUG.
  const struct {
    const char *text;
    LogLevel level;
  } expected[] = {
      {"[000000.000] boot: early", LOG_WARN},
      {"[000000.000] power: failed", LOG_ERROR},
      {"[000000.000] net: two", LOG_INFO},
      {"[000000.000] net: lines", LOG_INFO},
      {"[000000.000] state: www", LOG_DEBUG},
      {"www", LOG_DEBUG},
      {"www", LOG_DEBUG},
      {"[000000.000] logger: formatter unavailable", LOG_ERROR},
      {"[1234567.890] net: late", LOG_INFO},
  };
  const size_t count = sizeof(expected) / sizeof(expected[0]);
  assert(event_log_rows(&log, LOG_COLUMNS) == count);
  for (size_t row = 0; row < LOG_ROWS; ++row) {
    if (row < LOG_ROWS - count) {
      assert(page[row][0] == ' ' && levels[row] == LOG_INFO);  // Blank.
      continue;
    }
    size_t index = row - (LOG_ROWS - count);
    assert(!strncmp(
        page[row], expected[index].text, strlen(expected[index].text)));
    assert(levels[row] == expected[index].level);
    assert(!strstr(page[row], "][") && !strstr(page[row], "[W]") &&
           !strstr(page[row], "[E]") && !strstr(page[row], "[I]") &&
           !strstr(page[row], "[D]"));
  }
  // Three more columns of text fit on the first row of the wide entry.
  assert(strlen("[000000.000] state: ") + strspn(page[17] + 20, "w") ==
         LOG_COLUMNS);
  // The plain view shows the same text and needs no level storage.
  char plain[LOG_ROWS][LOG_COLUMNS + 1];
  event_log_view(&log, 0, LOG_ROWS, LOG_COLUMNS, &plain[0][0], LOG_COLUMNS + 1);
  assert(!memcmp(plain, page, sizeof(page)));

  event_log_levels(&log, LOG_ERROR, LOG_ERROR);  // Keep the close note out.
  finish();
  assert(!strncmp(fake.disk, "[000000.000][W] boot: early\n", 28));
  assert(strstr(fake.disk, "\n[000000.000][E] power: failed\n"));
  assert(strstr(fake.disk, "\n[000000.000][I] net: two\n"));
  assert(strstr(fake.disk, "\n[000000.000][I] net: lines\n"));
  assert(strstr(fake.disk, "\n[000000.000][D] state: www"));
  assert(
      strstr(fake.disk, "\n[000000.000][E] logger: formatter unavailable\n"));
  assert(strstr(fake.disk, "\n[1234567.890][I] net: late\n"));
  // Every file line has exactly one tag, directly after its stamp.
  for (const char *line = fake.disk; *line; line = strchr(line, '\n') + 1) {
    const char *stamp_end = strchr(line, ']');
    assert(line[0] == '[' && stamp_end && stamp_end[1] == '[' &&
           strchr("EWID", stamp_end[2]) && stamp_end[3] == ']' &&
           stamp_end[4] == ' ');
  }

  // Resizing the scrollback keeps the choice, and with it what old and new
  // records look like.
  static char larger[2 * LOG_SCROLLBACK_MIN];
  reset();
  event_log_display_tags(&log, false);
  event_log(&log, LOG_WARN, "net", "before");
  assert(event_log_resize(&log, larger, sizeof(larger)));
  assert(log.display_tags_hidden);
  event_log(&log, LOG_ERROR, "net", "after");
  event_log_view_levels(
      &log, 0, LOG_ROWS, LOG_COLUMNS, &page[0][0], LOG_COLUMNS + 1, levels);
  assert(!strncmp(page[20], "[000000.000] net: before", 24) &&
         levels[20] == LOG_WARN);
  assert(!strncmp(page[21], "[000000.000] net: after", 23) &&
         levels[21] == LOG_ERROR);

  // Shown again, new entries carry the tag on screen; a replay then leaves
  // them as they are and still restores the tag of the older hidden ones.
  memset(&fake, 0, sizeof(fake));
  reset();
  event_log_display_tags(&log, false);
  event_log(&log, LOG_INFO, "net", "hidden");
  event_log_display_tags(&log, true);
  event_log(&log, LOG_WARN, "net", "shown");
  view(0);
  assert(!strncmp(page[20], "[000000.000] net: hidden", 24));
  assert(!strncmp(page[21], "[000000.000][W] net: shown", 26));
  init_file(&fake, true);
  event_log_levels(&log, LOG_ERROR, LOG_ERROR);
  finish();
  assert(!strcmp(fake.disk,
                 "[000000.000][I] net: hidden\n[000000.000][W] net: shown\n"));
}

int main(void) {
  reservation_bounds();
  hidden_display_tags();
  reset();
  event_log(&log, LOG_DEBUG, "test", "hidden");
  assert(!log.next);
  event_log(&log, LOG_INFO, "test", "hello\033world\nnext");
  view(0);
  assert(strstr(page[20], "hello?world") &&
         strstr(page[21], "[000000.000][I] test: next"));
  event_log_time(&log, 1234);
  event_log_time(&log, 1);
  assert(log.ms == 1234);
  event_log_level(&log, LOG_ERROR);
  event_log(&log, LOG_WARN, "test", "hidden");
  assert(log.next == 2 && event_log_rows(&log, 66) == 0);
  event_log(&log, LOG_ERROR, "test", "failure");
  assert(log.next == 3 && event_log_rows(&log, 66) == 1);
  // 22 separate entries exactly fill 22 full-width rows at the minimum
  // capacity.
  reset();
  char full[45];
  memset(full, 'x', 44);
  full[44] = 0;
  for (unsigned i = 0; i < LOG_ROWS; ++i) {
    event_log(&log, LOG_INFO, "test", "%s", full);
  }
  assert(event_log_rows(&log, 66) == 22 && log.used == LOG_SCROLLBACK_MIN &&
         !log.truncated);
  // Repeated variable-size eviction and physical wrap, checked against an
  // independent flat reference of complete entries and every adjacent row.
  reset();
  char expected[100][4096];
  size_t count = 0, used = 0;
  uint32_t random = 7;
  for (unsigned iteration = 0; iteration < 300; ++iteration) {
    random = random * 1664525 + 1013904223;
    size_t n = 1 + random % 900;
    char body[1000];
    for (size_t i = 0; i < n; ++i) {
      body[i] = (i % 113 == 112) ? '\n' : (char)('a' + iteration % 26);
    }
    body[n] = 0;
    char record[1100];
    snprintf(
        record, sizeof(record), "%s%s", body, body[n - 1] == '\n' ? "" : "\n");
    for (char *line = record; *line;) {
      char *end = strchr(line, '\n');
      assert(end);
      size_t len = (size_t)(end - line) + 1;
      char prefixed[1200];
      snprintf(prefixed,
               sizeof(prefixed),
               "[000000.000][I] test: %.*s",
               (int)len,
               line);
      size_t need = strlen(prefixed) + LOG_HEADER;
      while (used + need > sizeof(history)) {
        used -= strlen(expected[0]) + LOG_HEADER;
        memmove(expected, expected + 1, (--count) * sizeof(expected[0]));
      }
      strcpy(expected[count++], prefixed);
      used += need;
      line = end + 1;
    }
    event_log(&log, LOG_INFO, "test", "%s", body);
    assert(log.used == used && log.end == (log.start + used) % log.capacity &&
           !log.truncated);
    char rows[100][67];
    memset(rows, ' ', sizeof(rows));
    size_t row = 0, col = 0;
    for (size_t k = 0; k < count; ++k) {
      for (size_t j = 0; expected[k][j]; ++j) {
        char c = expected[k][j];
        if (c == '\n') {
          ++row;
          col = 0;
        } else {
          if (col == 66) {
            ++row;
            col = 0;
          }
          rows[row][col++] = c;
        }
      }
    }
    assert(event_log_rows(&log, 66) == row);
    for (size_t offset = 0; offset <= row; ++offset) {
      view(offset);
      size_t end = row - offset, start = end > 22 ? end - 22 : 0,
             pad = 22 - (end - start);
      for (size_t i = 0; i < 22; ++i) {
        if (i < pad) {
          for (size_t j = 0; j < 66; ++j) {
            assert(page[i][j] == ' ');
          }
        } else {
          assert(!memcmp(page[i], rows[start + i - pad], 66));
        }
        assert(!page[i][66]);
      }
    }
  }
  // Resizing at configuration preserves boot entries and level filtering.
  static char larger[4096];
  reset();
  event_log(&log, LOG_INFO, "test", "boot retained");
  assert(!event_log_resize(&log, larger, LOG_SCROLLBACK_MIN - 1));
  assert(event_log_resize(&log, larger, sizeof(larger)));
  view(0);
  assert(strstr(page[21], "boot retained"));
  char medium[2001];
  memset(medium, 'm', 2000);
  medium[2000] = 0;
  event_log(&log, LOG_INFO, "test", "%s", medium);
  assert(!log.truncated);
  // File output remains complete even when one entry exceeds BOTH the screen
  // ring and file FIFO. It uses bounded streaming backpressure, not allocation
  // proportional to entry length. Only the display gets a truncation marker.
  reset();
  static Fake fake;
  fake = (Fake){0};
  init_file(&fake, true);
  static char huge[200001];
  memset(huge, 'z', sizeof(huge) - 1);
  huge[sizeof(huge) - 1] = 0;
  event_log(&log, LOG_ERROR, "test", "%s", huge);
  assert(log.truncated == 1 && log.used == log.capacity);
  view(0);
  assert(strstr(page[21], "[display truncated]"));
  event_log(&log, LOG_INFO, "test", "after giant");
  assert(log.used < 100 && event_log_rows(&log, 66) == 1);
  finish();
  assert(!f.failed && fake.size > 200000 &&
         !strstr(fake.disk, "display truncated"));
  const char *payload = strstr(fake.disk, "test: ") + 6;
  assert(!memcmp(payload, huge, 200000) && payload[200000] == '\n' &&
         strstr(payload + 200000, "after giant"));
  // UTF-8 survives boot replay and formatter/FIFO boundaries; the bitmap
  // console substitutes bytes without changing row/scroll accounting.
  reset();
  event_log(&log, LOG_INFO, "UTF8", "café 日本語 😀");
  fake = (Fake){0};
  init_file(&fake, true);
  static char unicode[12001];
  for (size_t i = 0; i < 12000; i += 3) {
    memcpy(unicode + i, "日", 3);
  }
  unicode[12000] = 0;
  event_log(&log, LOG_INFO, "UTF8", "%s", unicode);
  view(0);
  for (unsigned row = 0; row < LOG_ROWS; ++row) {
    for (unsigned col = 0; col < LOG_COLUMNS; ++col) {
      assert((unsigned char)page[row][col] < 127);
    }
  }
  finish();
  assert(strstr(fake.disk, "café 日本語 😀\n"));
  payload =
      strstr(strstr(fake.disk, "café 日本語 😀\n") + strlen("café 日本語 😀\n"),
             "UTF8: ") +
      6;
  assert(!memcmp(payload, unicode, 12000) && payload[12000] == '\n');
  for (int failure = 1; failure <= 4; ++failure) {
    reset();
    event_log(&log, LOG_ERROR, "test", "one");
    fake = (Fake){.fail = failure};
    init_file(&fake, true);
    finish();
    assert(f.failed);
    assert(fake.closes == (failure == 1 ? 0u : 1u));
  }
  reset();
  event_log(&log, LOG_ERROR, "test", "one");
  fake = (Fake){.short_write = true};
  init_file(&fake, true);
  finish();
  assert(f.failed && fake.closes == 1);
  reset();
  fake = (Fake){.exists = 2};
  init_file(&fake, true);
  finish();
  assert(fake.opens == 3 && !f.failed);
  reset();
  fake = (Fake){.exists = 1000};
  init_file(&fake, true);
  finish();
  assert(fake.opens == 1000 && f.failed);
  reset();
  fake = (Fake){.stall = true};
  init_file(&fake, true);
  log_file_tick(&f, UINT32_MAX - 10, true);
  log_file_tick(&f, 4990, true);
  assert(fake.timeouts == 1 && f.pending);
  // Rotation deletion can traverse an entire old file. Other logger
  // operations retain the short deadline tested above, including wrap.
  reset();
  fake = (Fake){.stall = true};
  init_file(&fake, true);
  log_file_tick(&f, UINT32_MAX - 10, true);
  f.op = LOG_REMOVE;
  log_file_tick(&f, (UINT32_MAX - 10) + 599999u, true);
  assert(!fake.timeouts && f.pending);
  log_file_tick(&f, (UINT32_MAX - 10) + 600000u, true);
  assert(fake.timeouts == 1 && f.pending);
  reset();
  fake = (Fake){0};
  init_file(&fake, true);
  log_file_tick(&f, 0, true);
  log_file_tick(&f, 1, true);
  log_file_tick(&f, 2, true);
  f.bytes = LOG_FILE_LIMIT;
  event_log(&log, LOG_ERROR, "test", "over cap");
  finish();
  assert(f.failed && fake.closes == 1);
  reset();
  event_log(&log, LOG_INFO, "timer", "small record");
  fake = (Fake){0};
  init_file(&fake, true);
  log_file_tick(&f, 0, false);
  log_file_tick(&f, 1, false);
  assert(!f.pending && !fake.writes);
  log_file_tick(&f, 1999, false);
  assert(!fake.writes);
  log_file_tick(&f, 2000, false);
  assert(fake.writes == 1 && f.pending);
  log_file_tick(&f, 2001, false);
  assert(!fake.syncs);
  log_file_tick(&f, 4999, false);
  assert(!fake.syncs);
  log_file_tick(&f, 5000, false);
  assert(fake.syncs == 1 && f.pending);
  log_file_tick(&f, 5001, false);
  assert(!f.dirty);
  log_file_tick(&f, 10001, false);
  assert(fake.syncs == 1);
  finish();
  reset();
  event_log(&log, LOG_INFO, "urgent", "older info");
  fake = (Fake){0};
  init_file(&fake, true);
  log_file_tick(&f, 0, false);
  log_file_tick(&f, 1, false);
  event_log(&log, LOG_ERROR, "urgent", "first error");
  log_file_tick(&f, 2, false);
  assert(fake.writes == 1);
  event_log(&log, LOG_ERROR, "urgent", "error during write");
  log_file_tick(&f, 3, false);
  assert(fake.writes == 2 && !fake.syncs);
  log_file_tick(&f, 4, false);
  assert(fake.syncs == 1);
  event_log(&log, LOG_ERROR, "urgent", "error during sync");
  log_file_tick(&f, 5, false);
  assert(fake.writes == 3);
  log_file_tick(&f, 6, false);
  assert(fake.syncs == 2);
  log_file_tick(&f, 7, false);
  assert(f.synced_cursor == f.urgent_through && !f.pending);
  event_log(&log, LOG_ERROR, "urgent", "busy storage");
  fake.busy = true;
  log_file_tick(&f, 8, false);
  assert(!f.pending);
  fake.busy = false;
  log_file_tick(&f, 9, false);
  assert(fake.writes == 4);
  log_file_tick(&f, 10, false);
  assert(fake.syncs == 3);
  log_file_tick(&f, 11, false);
  assert(f.synced_cursor == f.urgent_through);
  finish();
  reset();
  fake = (Fake){0};
  init_file(&fake, false);
  event_log(&log, LOG_ERROR, "test", "%s", huge);
  assert(log.truncated && !fake.opens);
  // Explicit diagnostics bypass quiet levels, remain visible afterward,
  // and drop their optional file tail instead of blocking on a full FIFO.
  reset();
  event_log_level(&log, LOG_ERROR);
  fake = (Fake){.busy = true};
  init_file(&fake, true);
  assert(event_log_diagnostics_begin(&log, true));
  assert(!event_log_diagnostics_begin(&log, true));
  event_log(&log, LOG_DEBUG, "details", "forced quiet-level detail");
  event_log_diagnostics_end(&log);
  view(0);
  assert(strstr(page[21], "forced quiet-level detail"));
  uint64_t generation = log.next;
  event_log(&log, LOG_INFO, "test", "filtered again");
  assert(log.next == generation);
  assert(event_log_diagnostics_begin(&log, true));
  event_log(&log, LOG_DEBUG, "details", "%s", huge);
  assert(log.diagnostic_file_dropped && !fake.writes && !fake.opens &&
         !f.failed);
  event_log_diagnostics_end(&log);
  fake.busy = false;
  event_log(&log, LOG_ERROR, "test", "normal error after optional snapshot");
  finish();
  assert(!f.failed && strstr(fake.disk, "forced quiet-level detail") &&
         strstr(fake.disk, "Diagnostic file output truncated") &&
         strstr(fake.disk, "normal error after optional snapshot"));
  // A full manual snapshot evicts the small screen ring's old INFO records.
  // Its DEBUG tail must remain visible at INFO, across wrap, resize and replay.
  reset();
  event_log(&log, LOG_INFO, "test", "old boot message");
  assert(event_log_diagnostics_begin(&log, true));
  for (unsigned i = 0; i < 200; ++i) {
    event_log(&log, LOG_DEBUG, "details", "snapshot row %03u", i);
  }
  event_log_diagnostics_end(&log);
  view(0);
  assert(event_log_rows(&log, LOG_COLUMNS) >= LOG_ROWS);
  assert(strstr(page[21], "snapshot row 199") &&
         strstr(page[0], "snapshot row 178"));
  view(1);
  assert(strstr(page[21], "snapshot row 198"));
  static char resized[4096];
  assert(event_log_resize(&log, resized, sizeof(resized)));
  view(0);
  assert(strstr(page[21], "snapshot row 199"));
  fake = (Fake){0};
  init_file(&fake, true);
  finish();
  assert(strstr(fake.disk, "snapshot row 199"));
  generation = log.next;
  event_log(&log, LOG_DEBUG, "test", "ordinary detail still hidden");
  assert(log.next == generation);
  // Automatic exit snapshots preserve the level filter.
  for (unsigned level = LOG_ERROR; level <= LOG_DEBUG; ++level) {
    reset();
    event_log_level(&log, (LogLevel)level);
    assert(event_log_diagnostics_begin(&log, false));
    event_log(&log, LOG_INFO, "FTP", "exit statistics");
    event_log(&log, LOG_DEBUG, "details", "exit details");
    event_log_diagnostics_end(&log);
    assert(log.next == (level < LOG_INFO ? 0u : level == LOG_INFO ? 1u : 2u));
    view(0);
    if (level == LOG_INFO) {
      assert(strstr(page[21], "[I] FTP: exit statistics"));
    }
    if (level == LOG_DEBUG) {
      assert(strstr(page[21], "[D] details: exit details"));
    }
  }
  // Every threshold pair, with/without a file sink, routes independently.
  // File-only events never change screen storage, generation or row counts.
  for (unsigned display = LOG_ERROR; display <= LOG_DEBUG; ++display) {
    for (unsigned disk = LOG_ERROR; disk <= LOG_DEBUG; ++disk) {
      for (unsigned enabled = 0; enabled < 2; ++enabled) {
        reset();
        event_log_levels(&log, (LogLevel)display, (LogLevel)disk);
        fake = (Fake){0};
        init_file(&fake, enabled);
        for (unsigned level = LOG_ERROR; level <= LOG_DEBUG; ++level) {
          uint64_t seq = log.next, rows = log.rows_added;
          size_t used_before = log.used;
          assert(event_log_enabled(&log, (LogLevel)level) ==
                 (level <= display || (enabled && level <= disk)));
          event_log(&log, (LogLevel)level, "route", "level%u", level);
          assert(log.next == seq + (level <= display));
          if (level > display) {
            assert(log.rows_added == rows && log.used == used_before);
          }
        }
        assert(event_log_diagnostics_begin(&log, false));
        event_log(&log, LOG_INFO, "exit", "summary");
        event_log(&log, LOG_DEBUG, "exit", "detail");
        event_log_diagnostics_end(&log);
        if (enabled) {
          finish();
        } else {
          log_file_tick(&f, 6000, true);
          assert(!fake.opens && !fake.writes && !fake.syncs);
        }
        view(0);
        for (unsigned level = LOG_ERROR; level <= LOG_DEBUG; ++level) {
          char marker[16];
          snprintf(marker, sizeof(marker), "level%u", level);
          bool on_screen = false;
          for (unsigned row = 0; row < LOG_ROWS; ++row) {
            if (strstr(page[row], marker)) {
              on_screen = true;
            }
          }
          assert(on_screen == (level <= display));
          assert((strstr(fake.disk, marker) != NULL) ==
                 (enabled && level <= disk));
        }
        assert((strstr(fake.disk, "exit: summary") != NULL) ==
               (enabled && disk >= LOG_INFO));
        assert((strstr(fake.disk, "exit: detail") != NULL) ==
               (enabled && disk >= LOG_DEBUG));
      }
    }
  }
  reset();
  event_log(&log, LOG_INFO, "boot", "file-only retained boot info");
  event_log_levels(&log, LOG_ERROR, LOG_DEBUG);
  fake = (Fake){0};
  init_file(&fake, true);
  assert(event_log_resize(&log, resized, sizeof(resized)) &&
         log.file_level == LOG_DEBUG);
  assert(!event_log_rows(&log, LOG_COLUMNS));
  generation = log.next;
  event_log(&log, LOG_DEBUG, "route", "%s", huge);
  assert(log.next == generation && !log.used && !log.truncated);
  finish();
  assert(strstr(fake.disk, "file-only retained boot info") &&
         fake.size > 200000);
  // Failed/closed sinks do not keep generating otherwise filtered diagnostics.
  assert(!event_log_enabled(&log, LOG_DEBUG));
  reset();
  event_log_levels(&log, LOG_INFO, LOG_DEBUG);
  fake = (Fake){.fail = LOG_OPEN + 1};
  init_file(&fake, true);
  finish();
  assert(f.failed && !event_log_enabled(&log, LOG_DEBUG));
  view(0);
  assert(strstr(page[21], "screen remains active"));
  LogDiagnosticTrigger trigger = {0};
  assert(event_log_diagnostic_request(&trigger, true, 0));
  assert(!event_log_diagnostic_request(
      &trigger, true, 10000)); /* Held button never repeats. */
  assert(!event_log_diagnostic_request(&trigger, false, 10001));
  assert(event_log_diagnostic_request(&trigger, true, 10002));
  assert(!event_log_diagnostic_request(&trigger, false, 10003));
  assert(!event_log_diagnostic_request(&trigger, true, 10004));
  assert(!event_log_diagnostic_request(&trigger, false, 15001));
  assert(event_log_diagnostic_request(&trigger, true, 15002));
  trigger = (LogDiagnosticTrigger){0};
  assert(event_log_diagnostic_request(&trigger, true, UINT32_MAX - 1000));
  assert(!event_log_diagnostic_request(&trigger, false, 0));
  assert(!event_log_diagnostic_request(&trigger, true, 3998));
  assert(!event_log_diagnostic_request(&trigger, false, 3999));
  assert(event_log_diagnostic_request(&trigger, true, 3999));
  puts(
      "Byte log ring: minimum screen, wrap/eviction, adjacent-row view model, "
      "full 200KB file entry, independent queue backpressure, "
      "ERROR/timers/failures, forced best-effort snapshots and button debounce "
      "PASS");
}
