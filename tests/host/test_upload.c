// Exercise the actual FTP upload state machine with delayed, failing storage.
#include "ftp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
  FtpSession f;
  FtpConfig c;
  FtpOp op, fail;
  unsigned delay;
  unsigned collisions;
  unsigned creates;
  unsigned drops;
  unsigned closes;
  unsigned publishes;
  bool block_control;
  bool write_authorized;
  bool exists;
  bool short_write;
  bool owned;
  bool open;
  bool fail_commit_after;
  bool directory;
  bool source;
  size_t source_pos;
  uint8_t pending[FTP_CHUNK], temp[4096], final[4096];
  size_t pending_n;
  size_t temp_n;
  size_t final_n;
  char wire[8192];
  size_t wire_n;
} Fake;

static void authorize(void *ctx, bool allowed) {
  Fake *s = ctx;
  if (allowed) {
    assert(s->c.writes && s->c.unlocked);
  }
  s->write_authorized = allowed;
}

static bool control(void *v, const void *p, size_t n) {
  Fake *s = v;
  if (s->block_control) {
    return false;
  }
  assert(s->wire_n + n < sizeof(s->wire));
  memcpy(s->wire + s->wire_n, p, n);
  s->wire_n += n;
  s->wire[s->wire_n] = 0;
  return true;
}

static bool data(void *v, const void *p, size_t n) {
  (void)v;
  (void)p;
  (void)n;
  return true;
}

static uint16_t listen_port(void *v, uint16_t a, uint16_t b) {
  (void)v;
  (void)b;
  return a;
}

static void unlisten(void *v) {
  (void)v;
}

static bool close_data(void *v, bool abort) {
  (void)v;
  (void)abort;
  return true;
}

static bool begin(void *v, FtpOp op, const char *path) {
  Fake *s = v;
  assert(!s->op && path[0] == '/');
  if (op == FTP_UPLOAD_CREATE || op == FTP_UPLOAD_WRITE ||
      op == FTP_UPLOAD_PUBLISH || op == FTP_UPLOAD_DROP ||
      op == FTP_UPLOAD_SYNC || op == FTP_UPLOAD_TRUNCATE ||
      op == FTP_DIRECT_OPEN) {
    assert(s->write_authorized);
  }
  s->op = op;
  s->delay = 3;
  return true;
}

static bool upload(void *v,
                   FtpOp op,
                   const char *path,
                   const char *temp,
                   const uint8_t *p,
                   size_t n) {
  Fake *s = v;
  assert(s->f.direct_upload || ftp_upload_temp_name(strrchr(temp, '/') + 1));
  assert(n <= FTP_CHUNK);
  assert(s->f.direct_upload || op == FTP_UPLOAD_CREATE || s->owned);
  memcpy(s->pending, p, n);
  s->pending_n = n;
  return begin(v, op, path);
}

static bool open_upload(void *v, const char *path, uint32_t offset) {
  Fake *s = v;
  s->source_pos = offset;
  return begin(v, FTP_DIRECT_OPEN, path);
}

static bool poll(void *v, FtpFsResult *r) {
  Fake *s = v;
  if (s->delay) {
    --s->delay;
    return false;
  }
  memset(r, 0, sizeof(*r));
  FtpOp op = s->op;
  s->op = 0;
  if (op == FTP_SOURCE_CLOSE) {
    s->source = false;
  }
  if (op == FTP_CLOSE) {
    assert(s->open);
    s->open = false;
    ++s->closes;
  }
  if (op == s->fail) {
    r->error = 1;
    return true;
  }
  switch (op) {
    case FTP_DIRECT_OPEN:
      if (s->source_pos && !s->exists) {
        r->error = FTP_UPLOAD_MISSING;
        break;
      }
      if (s->source_pos > s->final_n) {
        r->error = FTP_UPLOAD_RANGE;
        break;
      }
      if (!s->source_pos) {
        s->final_n = 0;
      }
      s->open = s->exists = true;
      break;
    case FTP_UPLOAD_TRUNCATE:
      s->final_n = s->source_pos;
      break;
    case FTP_STAT:
      r->error = s->exists ? 0 : FTP_UPLOAD_MISSING;
      r->size = (uint32_t)s->final_n;
      r->directory = s->directory;
      break;
    case FTP_SOURCE_OPEN:
      s->source = true;
      s->source_pos = 0;
      break;
    case FTP_SOURCE_CLOSE:
      s->source = false;
      break;
    case FTP_SOURCE_READ:
      r->bytes = (uint32_t)(s->final_n - s->source_pos);
      if (r->bytes > FTP_CHUNK) {
        r->bytes = FTP_CHUNK;
      }
      memcpy(r->data, s->final + s->source_pos, r->bytes);
      s->source_pos += r->bytes;
      break;
    case FTP_UPLOAD_CREATE:
      if (s->collisions) {
        --s->collisions;
        r->error = FTP_UPLOAD_EXISTS;
        break;
      }
      assert(!s->owned && !s->open);
      s->owned = s->open = true;
      s->temp_n = 0;
      ++s->creates;
      break;
    case FTP_UPLOAD_WRITE:
      assert(s->open);
      r->bytes = (uint32_t)(s->short_write ? s->pending_n / 2 : s->pending_n);
      if (s->f.direct_upload) {
        assert(s->source_pos + r->bytes <= sizeof(s->final));
        memcpy(s->final + s->source_pos, s->pending, r->bytes);
        s->source_pos += r->bytes;
        if (s->source_pos > s->final_n) {
          s->final_n = s->source_pos;
        }
        break;
      }
      assert(s->temp_n + r->bytes <= sizeof(s->temp));
      memcpy(s->temp + s->temp_n, s->pending, r->bytes);
      s->temp_n += r->bytes;
      break;
    case FTP_UPLOAD_SYNC:
      assert(s->open);
      break;
    case FTP_CLOSE:
      break;
    case FTP_UPLOAD_PUBLISH:
      assert(!s->open);
      ++s->publishes;
      memcpy(s->final, s->temp, s->temp_n);
      s->final_n = s->temp_n;
      s->exists = true;
      if (s->fail_commit_after) {
        r->error = 1;
      } else {
        s->owned = false;
      }
      break;
    case FTP_UPLOAD_DROP:
      assert(s->owned && !s->open);
      s->owned = false;
      ++s->drops;
      break;
    default:
      assert(0);
  }
  return true;
}

static void tick(Fake *s, unsigned n) {
  while (n--) {
    ftp_tick(&s->f, s->f.now + 1);
  }
}

static void line(Fake *s, const char *p) {
  while (*p) {
    tick(s, 1);
    p += ftp_feed(&s->f, (const uint8_t *)p, strlen(p));
  }
  tick(s, 1);
}

static void init(Fake *s, bool configured, bool unlocked) {
  memset(s, 0, sizeof(*s));
  s->c = (FtpConfig){.user = "user",
                     .password = "password",
                     .first = 50010,
                     .last = 50073,
                     .sessions = 1,
                     .writes = configured,
                     .unlocked = unlocked};
  FtpIo io = {.ctx = s,
              .fs_ctx = s,
              .begin = begin,
              .poll = poll,
              .control = control,
              .data = data,
              .listen = listen_port,
              .unlisten = unlisten,
              .close_data = close_data,
              .upload = upload,
              .write_authorization = authorize};
  ftp_init(&s->f, &s->c, &io);
  assert(ftp_accept(&s->f, 0));
  tick(s, 1);
  line(s, "USER user\r\nPASS password\r\nTYPE I\r\nEPSV\r\n");
  s->wire_n = 0;
  s->wire[0] = 0;
}

static void start(Fake *s) {
  ftp_connected(&s->f);
  line(s, "STOR /new file.bin\r\n");
  tick(s, 20);
}

static void feed(Fake *s, const uint8_t *p, size_t n) {
  unsigned bound = 0;
  while (n) {
    assert(++bound < 1000);
    size_t used = ftp_upload_receive(&s->f, p, n);
    p += used;
    n -= used;
    tick(s, 1);
  }
  tick(s, 10);
}

static void discard_events(void) {
  FtpEvent e;
  while (ftp_event_pop(&e))
    ;
}

static void event_tests(void) {
  Fake s;
  FtpEvent e;
  uint64_t id;
  uint8_t bytes[17] = {0};
  discard_events();
  init(&s, true, true);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_CONNECTED && !e.path[0]);
  id = e.session;
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_LOGIN && e.session == id &&
         !e.path[0]);
  assert(!ftp_event_pop(&e));
  start(&s);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_UPLOAD_START &&
         e.session == id && !strcmp(e.path, "/new file.bin"));
  feed(&s, bytes, sizeof(bytes));
  assert(!ftp_event_pop(&e));
  ftp_upload_eof(&s.f);
  while (!s.publishes) {
    tick(&s, 1);
    if (!s.publishes) {
      assert(!ftp_event_pop(&e));
    }
  }
  tick(&s, 5);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_TRANSFER_DONE &&
         e.bytes == 17 && e.transfer == FTP_TRANSFER_UPLOAD && e.code == 226);
  assert(!ftp_event_pop(&e));
  line(&s, "QUIT\r\n");
  tick(&s, 10);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_DISCONNECTED &&
         e.session == id);
  assert(!ftp_event_pop(&e));
  assert(ftp_accept(&s.f, s.f.now + 1));
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_CONNECTED && e.session > id);
  // Failures and cancellation cannot claim successful publication.
  FtpOp failures[] = {FTP_UPLOAD_SYNC, FTP_CLOSE, FTP_UPLOAD_PUBLISH};
  for (unsigned i = 0; i < 3; ++i) {
    discard_events();
    init(&s, true, true);
    start(&s);
    discard_events();
    s.fail = failures[i];
    feed(&s, bytes, 17);
    ftp_upload_eof(&s.f);
    tick(&s, 60);
    bool failed = false, io = false;
    while (ftp_event_pop(&e)) {
      assert(e.type != FTP_EVENT_TRANSFER_DONE);
      failed |= e.type == FTP_EVENT_TRANSFER_FAILED;
      io |= e.type == FTP_EVENT_STORAGE_ERROR;
    }
    assert(failed && io);
  }
  init(&s, true, true);
  start(&s);
  discard_events();
  line(&s, "ABOR\r\n");
  tick(&s, 40);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_TRANSFER_FAILED &&
         e.code == 226);
  assert(!ftp_event_pop(&e));
  // Overflow is counted and preserves queued records; no pointer ownership.
  uint64_t dropped = ftp_event_dropped();
  for (unsigned i = 0; i < FTP_EVENT_CAPACITY + 7; ++i) {
    ftp_event_busy();
  }
  assert(ftp_event_dropped() == dropped + 7);
  for (unsigned i = 0; i < FTP_EVENT_CAPACITY; ++i) {
    assert(ftp_event_pop(&e) && e.type == FTP_EVENT_BUSY && !e.path[0]);
  }
  assert(!ftp_event_pop(&e));
}

static void resumed_failures(void) {
  const FtpOp operations[] = {FTP_SOURCE_OPEN,
                              FTP_UPLOAD_CREATE,
                              FTP_SOURCE_READ,
                              FTP_UPLOAD_WRITE,
                              FTP_SOURCE_CLOSE};
  for (unsigned i = 0; i < sizeof(operations) / sizeof(*operations); ++i) {
    for (unsigned cancel = 0; cancel < 2; ++cancel) {
      Fake s;
      init(&s, true, true);
      s.exists = true;
      s.final_n = 2049;
      memset(s.final, 'x', s.final_n);
      ftp_connected(&s.f);
      line(&s, "REST 1025\r\nSTOR /existing.bin\r\n");
      for (unsigned n = 0; s.op != operations[i]; ++n) {
        assert(n < 200);
        tick(&s, 1);
      }
      if (cancel) {
        ftp_control_lost(&s.f);
      } else {
        s.fail = operations[i];
      }
      tick(&s, 100);
      assert(!s.open && !s.source && !s.owned && !s.f.storage_pending);
      assert(s.final_n == 2049);
      for (size_t k = 0; k < s.final_n; ++k) {
        assert(s.final[k] == 'x');
      }
      assert(!s.f.result.uploads && !s.f.result.received &&
             !s.f.result.written);
    }
  }
}

static void direct_tests(void) {
  Fake s;
  uint8_t bytes[2051];
  for (unsigned i = 0; i < sizeof(bytes); ++i) {
    bytes[i] = (uint8_t)(i * 37);
  }
  for (unsigned stop = 0; stop < 3; ++stop) {
    init(&s, true, true);
    s.c.direct_uploads = true;
    s.f.io.open_upload = open_upload;
    start(&s);
    feed(&s, bytes, 1025);
    if (stop == 0) {
      ftp_control_lost(&s.f);
    } else if (stop == 1) {
      line(&s, "ABOR\r\n");
    } else {
      ftp_stop(&s.f);
    }
    tick(&s, 40);
    assert(!s.open && !s.owned && !s.drops && !s.publishes &&
           s.final_n == 1025 && !memcmp(s.final, bytes, 1025));
    assert(!s.f.result.uploads && s.f.result.synced == 1025);
  }
  // One periodic checkpoint, including FIN arriving while fsync is pending.
  init(&s, true, true);
  s.c.direct_uploads = true;
  s.f.io.open_upload = open_upload;
  start(&s);
  feed(&s, bytes, 1025);
  ftp_tick(&s.f, s.f.now + 5000);
  assert(s.f.state == FTP_UPLOAD_CHECKPOINT);
  ftp_upload_eof(&s.f);
  ftp_data_lost(&s.f);
  tick(&s, 60);
  assert(s.f.result.uploads == 1 && s.f.result.synced == 1025 &&
         s.final_n == 1025);
  // Resume replaces suffix only on success and retains bytes on failure.
  init(&s, true, true);
  s.c.direct_uploads = true;
  s.f.io.open_upload = open_upload;
  s.exists = true;
  s.final_n = 2051;
  memcpy(s.final, bytes, 2051);
  ftp_connected(&s.f);
  line(&s, "REST 1025\r\nSTOR /new file.bin\r\n");
  tick(&s, 20);
  feed(&s, bytes, 17);
  ftp_upload_eof(&s.f);
  tick(&s, 60);
  assert(s.final_n == 1042 && !memcmp(s.final, bytes, 1025) &&
         !memcmp(s.final + 1025, bytes, 17) && s.f.result.uploads == 1);
  const FtpOp errors[] = {FTP_DIRECT_OPEN,
                          FTP_UPLOAD_WRITE,
                          FTP_UPLOAD_TRUNCATE,
                          FTP_UPLOAD_SYNC,
                          FTP_CLOSE};
  for (unsigned i = 0; i < sizeof(errors) / sizeof(*errors); ++i) {
    init(&s, true, true);
    s.c.direct_uploads = true;
    s.f.io.open_upload = open_upload;
    s.fail = errors[i];
    start(&s);
    if (errors[i] != FTP_DIRECT_OPEN) {
      feed(&s, bytes, 17);
      ftp_upload_eof(&s.f);
    }
    tick(&s, 80);
    assert(!s.open && !s.owned && !s.drops && !s.publishes &&
           !s.f.result.uploads && !s.f.storage_pending);
    assert(!strstr(s.wire, "226 Transfer complete") && s.f.result.io_errors);
  }
}

// APPE is an upload whose offset is the destination's current size.
static void append_tests(void) {
  Fake s;
  uint8_t previous[1500], added[17];
  for (unsigned i = 0; i < sizeof(previous); ++i) {
    previous[i] = (uint8_t)(i * 29 + 3);
  }
  for (unsigned i = 0; i < sizeof(added); ++i) {
    added[i] = (uint8_t)(200 + i);
  }
  for (unsigned direct = 0; direct < 2; ++direct) {
    // Existing file: the new bytes follow all previous contents. A REST
    // token before APPE is consumed and has no effect.
    init(&s, true, true);
    s.c.direct_uploads = direct;
    s.f.io.open_upload = open_upload;
    s.exists = true;
    s.final_n = sizeof(previous);
    memcpy(s.final, previous, sizeof(previous));
    ftp_connected(&s.f);
    line(&s, "REST 5\r\nAPPE /existing.bin\r\n");
    tick(&s, 60);
    assert(strstr(s.wire, "150 Opening binary upload connection") &&
           s.f.offset == sizeof(previous) && s.write_authorized);
    feed(&s, added, sizeof(added));
    ftp_upload_eof(&s.f);
    tick(&s, 80);
    assert(strstr(s.wire, "226 Transfer complete") &&
           s.final_n == sizeof(previous) + sizeof(added) &&
           !memcmp(s.final, previous, sizeof(previous)) &&
           !memcmp(s.final + sizeof(previous), added, sizeof(added)));
    assert(s.f.result.uploads == 1 && s.f.result.written == sizeof(added) &&
           !s.open && !s.source && !s.owned && !s.f.storage_pending);
    assert(direct ? !s.creates && !s.publishes
                  : s.creates == 1 && s.publishes == 1 &&
                        s.f.result.prefix_copied == sizeof(previous));
    // A missing destination is created, as STOR would.
    init(&s, true, true);
    s.c.direct_uploads = direct;
    s.f.io.open_upload = open_upload;
    ftp_connected(&s.f);
    line(&s, "appe new file.bin\r\n");
    tick(&s, 40);
    feed(&s, added, sizeof(added));
    ftp_upload_eof(&s.f);
    tick(&s, 80);
    assert(strstr(s.wire, "226 Transfer complete") &&
           s.final_n == sizeof(added) &&
           !memcmp(s.final, added, sizeof(added)) && s.exists &&
           s.f.result.uploads == 1 && !s.f.result.prefix_copied);
    // Text appended in TYPE A is converted; the existing bytes are not.
    init(&s, true, true);
    s.c.direct_uploads = direct;
    s.f.io.open_upload = open_upload;
    s.exists = true;
    s.final_n = 4;
    memcpy(s.final, "a\r\nb", 4);
    line(&s, "TYPE A\r\n");
    ftp_connected(&s.f);
    line(&s, "APPE /text.txt\r\n");
    tick(&s, 60);
    assert(strstr(s.wire, "150 Opening ASCII upload connection"));
    feed(&s, (const uint8_t *)"c\r\nd", 4);
    ftp_upload_eof(&s.f);
    tick(&s, 80);
    assert(s.final_n == 7 && !memcmp(s.final, "a\r\nbc\nd", 7));
    // Directories, the root and a local lock refuse before any mutation.
    init(&s, true, true);
    s.c.direct_uploads = direct;
    s.f.io.open_upload = open_upload;
    s.exists = s.directory = true;
    ftp_connected(&s.f);
    line(&s, "APPE /folder\r\n");
    tick(&s, 40);
    assert(!strncmp(s.wire, "550 ", 4) && s.f.state == FTP_IDLE);
    s.wire_n = 0;
    s.wire[0] = 0;
    line(&s, "APPE /\r\n");
    tick(&s, 10);
    assert(!strncmp(s.wire, "550 ", 4) && !s.creates && !s.open &&
           !s.f.result.uploads && !s.f.result.transferring);
    init(&s, true, false);
    s.c.direct_uploads = direct;
    s.f.io.open_upload = open_upload;
    line(&s, "APPE /locked.bin\r\n");
    assert(strstr(s.wire, "550 Writes disabled or locally locked") &&
           !s.write_authorized && !s.op);
  }
  // Cancelling during the size check leaves the destination untouched.
  for (unsigned direct = 0; direct < 2; ++direct) {
    init(&s, true, true);
    s.c.direct_uploads = direct;
    s.f.io.open_upload = open_upload;
    s.exists = true;
    s.final_n = sizeof(previous);
    memcpy(s.final, previous, sizeof(previous));
    ftp_connected(&s.f);
    line(&s, "APPE /existing.bin\r\n");
    while (s.op != FTP_STAT) {
      tick(&s, 1);
    }
    ftp_control_lost(&s.f);
    tick(&s, 60);
    assert(!s.open && !s.owned && !s.source && !s.f.storage_pending &&
           s.final_n == sizeof(previous) &&
           !memcmp(s.final, previous, sizeof(previous)) && !s.f.result.uploads);
  }
}

static void ascii_uploads(void) {
  const uint8_t wire[] =
      "first\r\nsecond\r\0third\n\rX\r\r\n\0\xff\xc3\xa9tail\r";
  const uint8_t local[] = "first\nsecond\rthird\n\rX\r\n\0\xff\xc3\xa9tail\r";
  // Every split, both storage modes, trailing CR and split CRLF/CR-NUL.
  for (unsigned direct = 0; direct < 2; ++direct) {
    for (size_t split = 0; split < sizeof(wire); ++split) {
      Fake s;
      init(&s, true, true);
      s.c.direct_uploads = direct;
      s.f.io.open_upload = open_upload;
      line(&s, "TYPE A N\r\n");
      start(&s);
      assert(strstr(s.wire, "150 Opening ASCII"));
      feed(&s, wire, split);
      feed(&s, wire + split, sizeof(wire) - 1 - split);
      ftp_upload_eof(&s.f);
      tick(&s, 80);
      assert(s.final_n == sizeof(local) - 1 &&
             !memcmp(s.final, local, s.final_n));
      assert(s.f.result.received == sizeof(wire) - 1 &&
             s.f.result.written == s.final_n && s.f.result.synced == s.final_n);
      assert(ftp_upload_credit(&s.f) == sizeof(wire) - 1 &&
             s.f.result.uploads == 1);
    }
  }
  Fake s;
  init(&s, true, true);
  line(&s, "TYPE A\r\n");
  start(&s);
  assert(ftp_upload_receive(&s.f, (const uint8_t *)"\r", 1) == 1);
  tick(&s, 10);
  assert(!ftp_upload_credit(&s.f) && !s.f.result.written && !s.f.chunk_length);
  assert(ftp_upload_receive(&s.f, (const uint8_t *)"\n", 1) == 1);
  tick(&s, 2);
  assert(!ftp_upload_credit(&s.f));
  tick(&s, 10);
  assert(ftp_upload_credit(&s.f) == 2 && s.f.result.written == 1);
  // Worst case: pending CR followed by a whole ordinary input chunk.
  uint8_t bytes[FTP_CHUNK];
  memset(bytes, 'x', sizeof(bytes));
  feed(&s, (const uint8_t *)"\r", 1);
  feed(&s, bytes, sizeof(bytes));
  ftp_upload_eof(&s.f);
  tick(&s, 80);
  assert(s.final_n == FTP_CHUNK + 2 && s.final[0] == '\n' &&
         s.final[1] == '\r' && !memcmp(s.final + 2, bytes, sizeof(bytes)));
  assert(ftp_upload_credit(&s.f) == FTP_CHUNK + 1);
  // A failed final-CR write or sync must not report success/return credit.
  for (unsigned fail = 0; fail < 2; ++fail) {
    init(&s, true, true);
    line(&s, "TYPE A\r\n");
    start(&s);
    feed(&s, (const uint8_t *)"\r", 1);
    s.fail = fail ? FTP_UPLOAD_SYNC : FTP_UPLOAD_WRITE;
    ftp_upload_eof(&s.f);
    tick(&s, 80);
    assert(!s.f.result.uploads && !s.exists &&
           !strstr(s.wire, "226 Transfer complete"));
    assert(!ftp_upload_credit(&s.f) && !s.f.ascii_cr);
  }
  // ABOR discards the decoder state; the next transfer cannot inherit CR.
  init(&s, true, true);
  line(&s, "TYPE A\r\n");
  start(&s);
  feed(&s, (const uint8_t *)"\r", 1);
  line(&s, "ABOR\r\n");
  tick(&s, 40);
  assert(!s.f.ascii_cr);
  line(&s, "EPSV\r\n");
  start(&s);
  feed(&s, (const uint8_t *)"\n", 1);
  ftp_upload_eof(&s.f);
  tick(&s, 80);
  assert(s.final_n == 1 && s.final[0] == '\n');
  // Limits apply to decoded disk bytes, not cumulative wire bytes.
  init(&s, true, true);
  line(&s, "TYPE A\r\n");
  start(&s);
  s.f.upload_received = UINT32_MAX;
  assert(ftp_upload_receive(&s.f, (const uint8_t *)"\r\n", 2) == 2);
  tick(&s, 10);
  assert(s.f.result.written == 1);
  s.f.upload_written = UINT32_MAX;
  assert(!ftp_upload_receive(&s.f, (const uint8_t *)"\r", 1));
  tick(&s, 40);
  assert(strstr(s.wire, "552"));
}

static void lost_upload_completion_reply(void) {
  // Once publication succeeds, losing the unsent 226 cannot roll back the
  // destination. Completion counters describe storage success, not receipt of
  // the reply by the client. Cover direct close and staged publication.
  for (unsigned direct = 0; direct < 2; ++direct) {
    Fake fake;
    init(&fake, true, true);
    fake.c.direct_uploads = direct;
    fake.f.io.open_upload = open_upload;
    start(&fake);
    const uint8_t content[] = "published before control loss";
    feed(&fake, content, sizeof(content));
    fake.block_control = true;
    ftp_upload_eof(&fake.f);
    tick(&fake, 50);
    assert(fake.exists && fake.final_n == sizeof(content));
    assert(!memcmp(fake.final, content, sizeof(content)));
    assert(fake.f.result.uploads == 1 && fake.f.result.transfers == 1);
    assert(fake.f.reply_length && !strstr(fake.wire, "226 Transfer complete"));
    assert(!fake.open && !fake.owned && !fake.f.storage_pending);
    ftp_control_lost(&fake.f);
    fake.block_control = false;
    tick(&fake, 20);
    assert(ftp_session_done(&fake.f) && !fake.f.reply_length);
    assert(!fake.drops && fake.closes == 1 && fake.publishes == !direct);
    assert(fake.exists && fake.final_n == sizeof(content));
    assert(!memcmp(fake.final, content, sizeof(content)));
    assert(!strstr(fake.wire, "226 Transfer complete"));
  }
}

static void upload_abort_close_failure(void) {
  for (unsigned direct = 0; direct < 2; ++direct) {
    Fake fake;
    init(&fake, true, true);
    fake.c.direct_uploads = direct;
    fake.f.io.open_upload = open_upload;
    start(&fake);
    const uint8_t content[] = "interrupted upload";
    feed(&fake, content, sizeof(content));
    fake.fail = FTP_CLOSE;
    line(&fake, "ABOR\r\n");
    tick(&fake, 40);
    assert(fake.closes == 1 && !fake.open && !fake.owned);
    assert(!fake.publishes && !fake.f.storage_pending);
    assert(fake.f.result.fs_errors == 1 && fake.f.result.io_errors == 1);
    assert(!fake.f.result.uploads && !fake.f.result.transfers);
    assert(strstr(fake.wire, "451 Filesystem failure"));
    assert(!strstr(fake.wire, "226 Abort complete") &&
           !strstr(fake.wire, "226 Transfer complete"));
    if (direct) {
      assert(!fake.drops && fake.exists && fake.final_n == sizeof(content));
      assert(!memcmp(fake.final, content, sizeof(content)));
    } else {
      assert(fake.drops == 1 && !fake.exists);
    }
    line(&fake, "NOOP\r\n");
    assert(strstr(fake.wire, "200 OK"));
  }
}

static void relock_tests(void) {
  const uint8_t bytes[] = "finish accepted data";
  for (unsigned direct = 0; direct < 2; ++direct) {
    for (unsigned late = 0; late < 2; ++late) {
      for (unsigned cancel = 0; cancel < 3; ++cancel) {
        Fake s;
        init(&s, true, true);
        s.c.direct_uploads = direct;
        s.f.io.open_upload = open_upload;
        ftp_connected(&s.f);
        const char *command = "STOR /new.bin\r\n";
        assert(ftp_feed(&s.f, (const uint8_t *)command, strlen(command)) ==
               strlen(command));
        assert(s.write_authorized && !s.f.storage_pending);
        s.c.unlocked =
            false;  // Relock before even the first storage submission.
        if (!late) {
          s.c.direct_uploads = !direct;
        }
        assert(s.f.direct_upload == direct);
        tick(&s, 20);
        feed(&s, bytes, sizeof(bytes));
        s.c.direct_uploads =
            !direct;  // Change again while data/completion may be pending.
        if (cancel == 1) {
          line(&s, "ABOR\r\n");
        } else if (cancel == 2) {
          ftp_control_lost(&s.f);
        } else {
          ftp_upload_eof(&s.f);
        }
        tick(&s, 80);
        assert(!s.open && !s.owned && !s.f.storage_pending &&
               !s.write_authorized);
        if (!cancel) {
          assert(s.f.result.uploads == 1 && s.final_n == sizeof(bytes));
          assert(!memcmp(s.final, bytes, sizeof(bytes)));
          assert(s.f.result.synced == sizeof(bytes));
        }
        if (cancel != 2) {
          unsigned creates = s.creates;
          s.wire_n = 0;
          s.wire[0] = 0;
          line(&s, "EPSV\r\nSTOR /blocked.bin\r\n");
          tick(&s, 20);
          assert(strstr(s.wire, "550 Writes disabled") && s.creates == creates);
          assert(!s.write_authorized && !s.op);
          assert(ftp_upload_unlock(&s.c));
          line(&s, "EPSV\r\n");
          start(&s);
          assert(s.write_authorized);
          assert(s.f.direct_upload == !direct);
          ftp_control_lost(&s.f);
          tick(&s, 80);
          assert(!s.write_authorized);
        }
      }
    }
  }
}
int main(void) {
  append_tests();
  relock_tests();
  lost_upload_completion_reply();
  upload_abort_close_failure();
  ascii_uploads();
  direct_tests();
  resumed_failures();
  event_tests();
  Fake s;
  uint8_t bytes[2049];
  for (unsigned i = 0; i < sizeof(bytes); ++i) {
    bytes[i] = (uint8_t)(i * 73);
  }
  // QUIT waits for data EOF, sync/close/publication and the terminal reply.
  // A sync error must still precede 221 and never become upload success.
  for (unsigned direct = 0; direct < 2; ++direct) {
    for (unsigned fail = 0; fail < 2; ++fail) {
      init(&s, true, true);
      s.c.direct_uploads = direct;
      s.f.io.open_upload = open_upload;
      start(&s);
      line(&s, "QUIT\r\n");
      feed(&s, bytes, sizeof(bytes));
      assert(s.f.quit_pending && !strstr(s.wire, "221"));
      if (fail) {
        s.fail = FTP_UPLOAD_SYNC;
      }
      ftp_upload_eof(&s.f);
      tick(&s, 80);
      assert(ftp_session_done(&s.f) && !s.open);
      if (fail) {
        const char *error = strstr(s.wire, "451"), *bye = strstr(s.wire, "221");
        assert(!strstr(s.wire, "226 Transfer complete") && error && bye &&
               error < bye);
      } else {
        assert(strstr(s.wire, "226 Transfer complete\r\n221 Goodbye\r\n") &&
               s.final_n == sizeof(bytes) &&
               !memcmp(s.final, bytes, sizeof(bytes)) &&
               s.f.result.synced == sizeof(bytes));
      }
    }
  }
  FtpConfig c = {0};
  assert(!ftp_upload_unlock(&c));
  c.writes = true;
  c.memory = true;
  assert(!ftp_upload_unlock(&c));
  c.memory = false;
  assert(ftp_upload_unlock(&c) && c.unlocked);
  for (unsigned auth = 0; auth < 3; ++auth) {
    init(&s, auth == 1, auth == 2);
    start(&s);
    assert(!s.creates && strstr(s.wire, "550"));
  }
  init(&s, true, true);
  s.exists = true;
  memcpy(s.final, "original", 8);
  s.final_n = 8;
  start(&s);
  assert(s.creates && !memcmp(s.final, "original", 8));
  feed(&s, bytes, 17);
  ftp_upload_eof(&s.f);
  tick(&s, 40);
  assert(s.final_n == 17 && !memcmp(s.final, bytes, 17));
  for (size_t n = 0; n <= sizeof(bytes);
       n = n ? sizeof(bytes) + 1 : sizeof(bytes)) {
    init(&s, true, true);
    s.collisions = 2;
    start(&s);
    assert(s.f.state == FTP_UPLOAD_RECEIVING && s.creates == 1 && !s.exists);
    feed(&s, bytes, n);
    assert(!s.exists && !strstr(s.wire, "226"));
    ftp_upload_eof(&s.f);
    tick(&s, 40);
    assert(s.exists && s.final_n == n && !memcmp(s.final, bytes, n) &&
           !s.owned && !s.open);
    assert(s.f.result.received == n && s.f.result.written == n &&
           s.f.result.synced == n && s.f.result.uploads == 1 &&
           strstr(s.wire, "226 Transfer complete"));
  }
  // No receive credit before the asynchronous write has completed.
  init(&s, true, true);
  start(&s);
  assert(ftp_upload_receive(&s.f, bytes, 1024) == 1024);
  assert(!ftp_upload_receive(&s.f, bytes, 1) && !ftp_upload_credit(&s.f));
  tick(&s, 2);
  assert(!ftp_upload_credit(&s.f));
  tick(&s, 10);
  assert(ftp_upload_credit(&s.f) == 1024 && !ftp_upload_credit(&s.f));
  ftp_stop(&s.f);
  tick(&s, 30);
  assert(s.drops == 1 && !s.exists);
  for (unsigned fail = FTP_UPLOAD_WRITE; fail <= FTP_UPLOAD_PUBLISH; ++fail) {
    init(&s, true, true);
    s.exists = true;
    memcpy(s.final, "original", 8);
    s.final_n = 8;
    start(&s);
    s.fail = (FtpOp)fail;
    feed(&s, bytes, 17);
    ftp_upload_eof(&s.f);
    tick(&s, 60);
    assert(s.final_n == 8 && !memcmp(s.final, "original", 8) &&
           !strstr(s.wire, "226 Transfer complete"));
  }
  init(&s, true, true);
  s.exists = true;
  memcpy(s.final, "original", 8);
  s.final_n = 8;
  start(&s);
  feed(&s, bytes, 17);
  line(&s, "ABOR\r\n");
  tick(&s, 30);
  assert(s.final_n == 8 && !memcmp(s.final, "original", 8));
  FtpOp failures[] = {FTP_STAT,
                      FTP_UPLOAD_CREATE,
                      FTP_UPLOAD_WRITE,
                      FTP_UPLOAD_SYNC,
                      FTP_CLOSE,
                      FTP_UPLOAD_PUBLISH};
  for (unsigned i = 0; i < sizeof(failures) / sizeof(*failures); ++i) {
    init(&s, true, true);
    s.fail = failures[i];
    start(&s);
    if (s.f.state == FTP_UPLOAD_RECEIVING) {
      assert(ftp_upload_receive(&s.f, bytes, 17) == 17);
      ftp_upload_eof(&s.f);
    }
    tick(&s, 60);
    assert(!strstr(s.wire, "226 Transfer complete") && !s.exists && !s.open &&
           !s.f.storage_pending);
    assert(s.f.state == FTP_IDLE);
    if (s.fail == FTP_UPLOAD_PUBLISH) {
      assert(s.owned && !s.drops && s.f.result.retained_temps == 1);
    } else {
      assert(!s.owned);
    }
    line(&s, "NOOP\r\n");
    assert(strstr(s.wire, "200"));
  }
  init(&s, true, true);
  s.short_write = true;
  start(&s);
  assert(ftp_upload_receive(&s.f, bytes, 17) == 17);
  ftp_upload_eof(&s.f);
  tick(&s, 50);
  assert(!s.exists && s.drops == 1 && s.f.result.written == 8 &&
         !s.f.result.synced && !ftp_upload_credit(&s.f));
  // Destination appears after initial stat: last completed replacement wins.
  init(&s, true, true);
  start(&s);
  feed(&s, bytes, 17);
  s.exists = true;
  memcpy(s.final, "original", 8);
  s.final_n = 8;
  ftp_upload_eof(&s.f);
  tick(&s, 40);
  assert(s.final_n == 17 && !memcmp(s.final, bytes, 17) &&
         strstr(s.wire, "226 Transfer complete"));
  init(&s, true, true);
  s.collisions = 20;
  start(&s);
  tick(&s, 120);
  assert(!s.creates && !s.drops && s.f.state == FTP_IDLE);
  init(&s, true, true);
  s.fail_commit_after = true;
  start(&s);
  feed(&s, bytes, 17);
  ftp_upload_eof(&s.f);
  tick(&s, 40);
  assert(s.exists && s.owned && !s.drops && s.f.result.retained_temps == 1 &&
         !strstr(s.wire, "226 Transfer complete"));
  // Cancel/loss at each in-flight pre-commit step: drain before owned cleanup.
  FtpOp cancel_ops[] = {FTP_STAT,
                        FTP_UPLOAD_CREATE,
                        FTP_UPLOAD_WRITE,
                        FTP_UPLOAD_SYNC,
                        FTP_CLOSE};
  for (unsigned lost = 0; lost < 3; ++lost) {
    for (unsigned i = 0; i < sizeof(cancel_ops) / sizeof(*cancel_ops); ++i) {
      init(&s, true, true);
      ftp_connected(&s.f);
      line(&s, "STOR /cancel.bin\r\n");
      for (unsigned bound = 0; s.op != cancel_ops[i]; ++bound) {
        assert(bound < 100);
        if (s.f.state == FTP_UPLOAD_RECEIVING && !s.f.upload_eof) {
          assert(ftp_upload_receive(&s.f, bytes, 17) == 17);
          ftp_upload_eof(&s.f);
        }
        tick(&s, 1);
      }
      bool complete_stream = s.f.upload_eof;
      if (lost == 0) {
        line(&s, "ABOR\r\n");
      } else if (lost == 1) {
        ftp_control_lost(&s.f);
      } else {
        ftp_data_lost(&s.f);
      }
      tick(&s, 60);
      assert(!s.open && !s.owned && !s.f.storage_pending);
      if (lost == 2 && complete_stream) {
        assert(s.exists && s.final_n == 17 && !memcmp(s.final, bytes, 17) &&
               strstr(s.wire, "226 Transfer complete"));
      } else {
        assert(!s.exists && !strstr(s.wire, "226 Transfer complete"));
      }
    }
  }
  // EOF transfers ownership of the complete stream to storage, including a
  // final buffered ASCII CR. Reset at each remaining job must neither drop a
  // staged upload nor change success into a 426 after publication.
  const FtpOp eof_ops[] = {FTP_UPLOAD_WRITE,
                           FTP_UPLOAD_TRUNCATE,
                           FTP_UPLOAD_SYNC,
                           FTP_CLOSE,
                           FTP_UPLOAD_PUBLISH};
  for (unsigned direct = 0; direct < 2; ++direct) {
    for (unsigned i = 0; i < sizeof(eof_ops) / sizeof(*eof_ops); ++i) {
      if ((direct && eof_ops[i] == FTP_UPLOAD_PUBLISH) ||
          (!direct && eof_ops[i] == FTP_UPLOAD_TRUNCATE)) {
        continue;
      }
      for (unsigned failed = 0; failed < 2; ++failed) {
        init(&s, true, true);
        s.c.direct_uploads = direct;
        s.f.io.open_upload = open_upload;
        line(&s, "TYPE A\r\n");
        start(&s);
        assert(ftp_upload_receive(&s.f, (const uint8_t *)"x\r", 2) == 2);
        ftp_upload_eof(&s.f);
        for (unsigned bound = 0; s.op != eof_ops[i]; ++bound) {
          assert(bound < 100);
          tick(&s, 1);
        }
        if (failed) {
          s.fail = eof_ops[i];
        }
        ftp_data_lost(&s.f);
        // Crossing the old passive-accept deadline must not cancel disk work.
        ftp_tick(&s.f, s.f.now + 16000);
        tick(&s, 100);
        assert(!s.open && !s.f.storage_pending && s.f.state == FTP_IDLE);
        if (failed) {
          assert(s.f.result.io_errors &&
                 !strstr(s.wire, "226 Transfer complete"));
        } else {
          assert(s.exists && s.final_n == 2 && !memcmp(s.final, "x\r", 2) &&
                 !s.f.result.aborts && strstr(s.wire, "226 Transfer complete"));
        }
      }
    }
  }
  init(&s, true, true);
  start(&s);
  s.f.upload_written = UINT32_MAX;
  assert(!ftp_upload_receive(&s.f, bytes, 1));
  tick(&s, 30);
  assert(!s.exists && s.drops == 1 && strstr(s.wire, "552"));
  // Cleanup failure keeps the exact owned temp and cannot spin forever.
  init(&s, true, true);
  start(&s);
  s.fail = FTP_UPLOAD_DROP;
  ftp_stop(&s.f);
  tick(&s, 40);
  assert(s.owned && s.f.result.retained_temps == 1 && s.f.result.stopped &&
         !s.f.storage_pending);
  // A dispatched commit is an explicit boundary, including lost final replies.
  for (unsigned lost = 0; lost < 2; ++lost) {
    init(&s, true, true);
    start(&s);
    feed(&s, bytes, 17);
    ftp_upload_eof(&s.f);
    for (unsigned bound = 0; s.op != FTP_UPLOAD_PUBLISH; ++bound) {
      assert(bound < 40);
      tick(&s, 1);
    }
    if (lost) {
      ftp_control_lost(&s.f);
    } else {
      line(&s, "ABOR\r\n");
    }
    tick(&s, 30);
    assert(s.exists && s.final_n == 17 && !s.owned && !s.drops);
    if (!lost) {
      assert(strstr(s.wire, "225 Commit") &&
             strstr(s.wire, "226 Transfer complete"));
    }
  }
  char path[FTP_PATH];
  assert(!ftp_path("/", "/F0000001.TMP", path) &&
         !ftp_path("/", "/f0a0b001.tmp/x", path));
  puts(
      "FTP uploads: authorization, exclusive temps, integrity, storage credit, "
      "write/sync/close/commit failures, ambiguous commit retention, "
      "collisions, cancellation and size limit passed");
}
