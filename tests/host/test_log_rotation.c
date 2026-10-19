// Production log state machine with a bounded fake filesystem and fault
// injection.
#include "event_log.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
  bool exists;
  size_t size;
  char data[8192];
} Disk;

static Disk disk[LOG_FILE_MAX_COUNT];
static EventLog log;
static LogFile file;
static char history[4096];
static uint32_t now;
static struct {
  bool pending;
  bool busy;
  bool opened;
  bool dirty;
  bool short_write;
  LogOp op;
  unsigned slot;
  unsigned checks;
  unsigned removes;
  unsigned renames;
  int fail;
  char data[LOG_BATCH];
  size_t n;
} io;

static bool begin(
    void *ctx, LogOp op, unsigned slot, const char *data, size_t n) {
  (void)ctx;
  if (io.busy) {
    return false;
  }
  assert(!io.pending && slot < LOG_FILE_MAX_COUNT);
  if (op == LOG_REMOVE || op == LOG_RENAME) {
    assert(!io.opened && io.checks >= LOG_FILE_MAX_COUNT);
  }
  if (op == LOG_CHECK) {
    assert(!io.opened);
    ++io.checks;
  }
  if (op == LOG_CLOSE) {
    assert(!io.dirty || file.failed);
  }
  io.pending = true;
  io.op = op;
  io.slot = slot;
  io.n = n;
  assert(n <= sizeof(io.data));
  memcpy(io.data, data, n);
  return true;
}

static bool poll(void *ctx, int *error, size_t *n) {
  (void)ctx;
  assert(io.pending);
  io.pending = false;
  *error = 0;
  *n = 0;
  if (io.fail == (int)io.op + 1) {
    *error = 7;
    return true;
  }
  Disk *d = &disk[io.slot];
  switch (io.op) {
    case LOG_CHECK:
      if (d->exists) {
        if (d->size < sizeof(LOG_FILE_MAGIC) - 1 ||
            memcmp(d->data, LOG_FILE_MAGIC, sizeof(LOG_FILE_MAGIC) - 1)) {
          *error = -4;
        } else {
          *n = 1;
        }
      }
      break;
    case LOG_REMOVE:
      assert(d->exists);
      memset(d, 0, sizeof(*d));
      ++io.removes;
      break;
    case LOG_RENAME:
      assert(d->exists && io.slot + 1 < LOG_FILE_MAX_COUNT &&
             !disk[io.slot + 1].exists);
      disk[io.slot + 1] = *d;
      memset(d, 0, sizeof(*d));
      ++io.renames;
      break;
    case LOG_OPEN:
      if (d->exists) {
        *error = 8;
      } else {
        assert(!io.opened);
        d->exists = true;
        io.opened = true;
        io.dirty = true;
      }
      break;
    case LOG_WRITE:
    case LOG_HEADER_WRITE:
      assert(io.opened && d->size + io.n <= file.max_bytes &&
             d->size + io.n < sizeof(d->data));
      *n = io.n - (io.short_write ? 1 : 0);
      memcpy(d->data + d->size, io.data, *n);
      d->size += *n;
      io.dirty = true;
      break;
    case LOG_SYNC:
      assert(io.opened);
      io.dirty = false;
      break;
    case LOG_CLOSE:
      assert(io.opened);
      io.opened = false;
      break;
  }
  return true;
}

static void timeout(void *ctx) {
  (void)ctx;
  assert(!"unexpected timeout");
}

static bool drain(void *ctx) {
  (void)ctx;
  uint64_t before = file.cursor;
  for (unsigned i = 0; i < 1000 && before == file.cursor && !file.failed; ++i) {
    log_file_tick(&file, ++now, true);
  }
  return !file.failed && file.cursor > before;
}

static void boot(unsigned keep) {
  memset(&io, 0, sizeof(io));
  event_log_init(&log, 0, history, sizeof(history));
  LogIo adapter = {NULL, begin, poll, timeout, 8, drain};
  log_file_init(&file, &log, &adapter, true, now);
  assert(log_file_rotate_config(&file, 4096, keep, "test-build"));
}

static void finish(void) {
  log_file_finish(&file);
  for (unsigned i = 0; i < 20000 && !file.finished; ++i) {
    log_file_tick(&file, ++now, true);
  }
  assert(file.finished && !file.pending);
}

static void clean(void) {
  memset(disk, 0, sizeof(disk));
  now = 0;
}

static void seed(unsigned slot, const char *text) {
  disk[slot].exists = true;
  disk[slot].size = (size_t)snprintf(disk[slot].data,
                                     sizeof(disk[slot].data),
                                     LOG_FILE_MAGIC "# build=old\n%s",
                                     text);
}

static const char *body(unsigned slot) {
  assert(disk[slot].exists);
  const char *p = strchr(disk[slot].data, '\n');
  assert(p);
  p = strchr(p + 1, '\n');
  assert(p);
  return p + 1;
}

int main(void) {
  clean();
  for (unsigned i = 0; i < 6; ++i) {
    boot(3);
    event_log(&log, LOG_INFO, "test", "boot %u", i);
    finish();
    assert(!file.failed);
  }
  assert(strstr(body(0), "boot 5") && strstr(body(1), "boot 4") &&
         strstr(body(2), "boot 3") && !disk[3].exists);
  // Lowering retention removes only validated files, including old higher
  // slots.
  seed(31, "oldest");
  boot(1);
  event_log(&log, LOG_INFO, "test", "keep one");
  finish();
  assert(!file.failed);
  for (unsigned i = 1; i < 32; ++i) {
    assert(!disk[i].exists);
  }
  // A long single entry is complete across rotated files despite screen
  // truncation.
  clean();
  boot(8);
  static char giant[12001];
  memset(giant, 'x', sizeof(giant) - 1);
  event_log(&log, LOG_ERROR, "test", "%s", giant);
  finish();
  assert(!file.failed && file.rotations == 3);
  static char joined[20000];
  joined[0] = 0;
  for (int i = 2; i >= 0; --i) {
    strcat(joined, body((unsigned)i));
  }
  const char *p = strstr(joined, "test: ");
  assert(p);
  p += 6;
  assert(!memcmp(p, giant, 12000) && p[12000] == '\n' && !p[12001]);
  assert(file.synced_cursor == file.urgent_through && log.truncated == 1);
  // Continuous service never exceeds configured count/size.
  clean();
  boot(2);
  for (unsigned i = 0; i < 500; ++i) {
    event_log(&log, LOG_INFO, "test", "row %u: %0200u", i, i);
    for (unsigned j = 0; j < 5; ++j) {
      log_file_tick(&file, ++now, true);
    }
  }
  finish();
  assert(!file.failed && file.rotations > 20);
  assert(disk[0].exists && disk[1].exists && !disk[2].exists &&
         strstr(body(0), "row 499:"));
  for (unsigned i = 0; i < 32; ++i) {
    assert(disk[i].size <= 4096);
  }
  // Gaps from interrupted rotation, and new-build IDs, don't reset retention.
  clean();
  seed(0, "newer");
  seed(3, "older");
  boot(4);
  finish();
  assert(!file.failed && strstr(body(1), "newer") && !disk[3].exists);
  // Unrecognized content is never removed, and fails before ANY mutation.
  clean();
  seed(0, "preserve");
  disk[31].exists = true;
  strcpy(disk[31].data, "unrelated");
  disk[31].size = 9;
  boot(2);
  finish();
  assert(file.failed && !io.removes && !io.renames &&
         strstr(body(0), "preserve") && !strcmp(disk[31].data, "unrelated"));
  for (unsigned op = 0; op <= LOG_HEADER_WRITE; ++op) {
    clean();
    seed(0, "newer");
    seed(1, "oldest");
    boot(2);
    io.fail = (int)op + 1;
    event_log(&log, LOG_ERROR, "test", "trigger");
    finish();
    assert(file.failed);
  }
  clean();
  boot(2);
  io.short_write = true;
  event_log(&log, LOG_ERROR, "test", "short");
  finish();
  assert(file.failed);
  clean();
  boot(2);
  io.busy = true;
  for (unsigned i = 0; i < 10; ++i) {
    log_file_tick(&file, ++now, true);
  }
  assert(!file.pending && !file.failed);
  io.busy = false;
  finish();
  assert(!file.failed);
  clean();
  boot(2);
  file.enabled = false;
  event_log(&log, LOG_ERROR, "test", "screen only");
  log_file_tick(&file, ++now, true);
  assert(!io.checks && !disk[0].exists && log.next);
  assert(!log_file_rotate_config(&file, 4095, 2, "x"));
  assert(!log_file_rotate_config(&file, 4096, 0, "x"));
  assert(!log_file_rotate_config(&file, 4096, 33, "x"));
  puts(
      "Log rotation: byte/count bounds, restart retention, giant entries, "
      "ERROR sync, reduced retention, foreign files and failure injection "
      "PASS");
}
