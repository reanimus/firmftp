/* SPDX-License-Identifier: GPL-3.0-only */
#include "ftp.h"
#include "ftp_time.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
  FtpSession f;
  FtpConfig c;
  FtpOp op;
  unsigned delay;
  unsigned jobs_started;
  unsigned jobs_completed;
  unsigned opened;
  unsigned closed;
  unsigned read_count;
  unsigned size;
  int fail;
  int fail_result;
  FtpFsResult entry;
  unsigned dir_next;
  unsigned dir_open;
  unsigned dir_close;
  char data[8192];
  size_t data_n;
  bool block;
  bool write_authorized;
  bool close_blocked;
  unsigned close_attempts;
  bool short_read;
  bool directory;
  bool shared_storage_busy;
  char wire[4096];
  size_t n;
  unsigned killed;
  uint8_t read_byte;
  bool patterned_read;
  uint32_t read_position;
  uint32_t seek_offset;
  unsigned seeks;
  bool empty_file;
  unsigned hash_idle_ticks;
} Fake;

static void authorize(void *ctx, bool allowed) {
  Fake *s = ctx;
  if (allowed) {
    assert(s->c.writes && s->c.unlocked);
  }
  s->write_authorized = allowed;
}

static bool send_control(void *v, const void *p, size_t n) {
  Fake *s = v;
  if (s->block) {
    return false;
  }
  assert(s->n + n < sizeof(s->wire));
  memcpy(s->wire + s->n, p, n);
  s->n += n;
  s->wire[s->n] = 0;
  return true;
}

static bool send_data(void *v, const void *p, size_t n) {
  Fake *s = v;
  if (s->block) {
    return false;
  }
  assert(n <= 1024 && s->data_n + n < sizeof(s->data));
  memcpy(s->data + s->data_n, p, n);
  s->data_n += n;
  s->data[s->data_n] = 0;
  return true;
}

static uint16_t listen_port(void *v, uint16_t a, uint16_t b) {
  (void)v;
  assert(a <= b);
  return a;
}

static void unlisten(void *v) {
  (void)v;
}

static bool close_data(void *v, bool abort) {
  Fake *s = v;
  if (abort) {
    ++s->killed;
  } else {
    ++s->close_attempts;
    if (s->close_blocked) {
      return false;
    }
  }
  return !s->block;
}

static bool begin(void *v, FtpOp op, const char *path) {
  Fake *s = v;
  if (s->shared_storage_busy) {
    return false;
  }
  assert(!s->op);
  assert(path[0] == '/');
  s->op = op;
  ++s->jobs_started;
  s->delay = 2;
  return true;
}

static bool storage_busy(void *v) {
  return ((Fake *)v)->shared_storage_busy;
}

static bool manage(void *v, FtpOp op, const char *from, const char *to) {
  assert(from[0] == '/' && to[0] == '/');
  return begin(v, op, to);
}

static bool seek_file(void *ctx, uint32_t offset) {
  Fake *fake = ctx;
  if (!begin(ctx, FTP_SEEK, "/file")) {
    return false;
  }
  fake->seek_offset = offset;
  ++fake->seeks;
  return true;
}

static bool set_time(void *ctx, const char *path, uint32_t timestamp) {
  assert(timestamp != 0);
  return begin(ctx, FTP_SET_TIME, path);
}

static bool poll(void *v, FtpFsResult *r) {
  Fake *s = v;
  assert(s->op);
  if (s->delay) {
    --s->delay;
    return false;
  }
  memset(r, 0, sizeof(*r));
  r->error = s->fail == (int)s->op ? (s->fail_result ? s->fail_result : 1) : 0;
  if (!r->error) {
    switch (s->op) {
      case FTP_DIROPEN:
        ++s->dir_open;
        break;
      case FTP_DIRCLOSE:
        ++s->dir_close;
        break;
      case FTP_DIRNEXT:
        *r = s->entry;
        r->end = s->dir_next++ > 0;
        break;
      case FTP_STAT:
        *r = s->entry;
        r->size = s->size ? s->size : 17;
        r->directory = s->directory;
        break;
      case FTP_OPEN:
        ++s->opened;
        s->read_position = 0;
        break;
      case FTP_SEEK:
        s->read_position = s->seek_offset;
        break;
      case FTP_SET_TIME:
        r->modified = 1704067200;  // 2024-01-01 00:00:00 local FAT time.
        break;
      case FTP_READ:
        r->bytes =
            s->short_read
                ? 0
                : (s->size ? (s->f.remaining > FTP_CHUNK ? FTP_CHUNK
                                                         : s->f.remaining)
                           : 17);
        if (s->f.state == FTP_HASH_READ) {
          // A digest reads to end of file instead of a stat-derived count.
          uint32_t length = s->empty_file ? 0 : s->size ? s->size : 17;
          uint32_t left =
              s->read_position < length ? length - s->read_position : 0;
          r->bytes = s->short_read ? 0 : left > FTP_CHUNK ? FTP_CHUNK : left;
        }
        memset(r->data, s->read_byte ? s->read_byte : 0x5a, r->bytes);
        if (s->patterned_read) {
          for (uint32_t index = 0; index < r->bytes; ++index) {
            r->data[index] = (uint8_t)((s->read_position + index) % 251);
          }
        }
        s->read_position += r->bytes;
        ++s->read_count;
        break;
      default:
        break;
    }
  }
  if (s->op == FTP_CLOSE) {
    ++s->closed;
  }
  s->op = FTP_FS_NONE;
  ++s->jobs_completed;
  return true;
}

static void ticks(Fake *s, unsigned n) {
  while (n--) {
    ftp_tick(&s->f, s->f.now + 1);
    if (s->f.state == FTP_HASH_READ && !s->f.storage_pending) {
      ++s->hash_idle_ticks;
    }
  }
}

static void line(Fake *s, const char *p) {
  while (*p) {
    ticks(s, 1);
    size_t n = ftp_feed(&s->f, (const uint8_t *)p, strlen(p));
    p += n;
  }
  ticks(s, 1);
}

static void init(Fake *s) {
  memset(s, 0, sizeof(*s));
  s->c = (FtpConfig){.user = "user",
                     .password = "private-password",
                     .port = 2121,
                     .first = 50010,
                     .last = 50073,
                     .sessions = 4};
  FtpIo io = {.ctx = s,
              .fs_ctx = s,
              .begin = begin,
              .poll = poll,
              .control = send_control,
              .data = send_data,
              .listen = listen_port,
              .unlisten = unlisten,
              .close_data = close_data,
              .storage_busy = storage_busy,
              .write_authorization = authorize};
  ftp_init(&s->f, &s->c, &io);
  assert(ftp_accept(&s->f, UINT32_MAX - 100));
  ticks(s, 1);
  line(s, "USER user\r\nPASS private-password\r\nTYPE I\r\nEPSV\r\n");
  assert(s->f.result.authenticated);
  s->n = 0;
  s->wire[0] = 0;
}

static void pipelined_read(void) {
  Fake s;
  init(&s);
  s.size = 4 * FTP_CHUNK;
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  while (!s.f.transfer_queued) {
    ticks(&s, 1);
  }
  assert(s.f.transfer_queued == FTP_CHUNK && s.f.storage_pending &&
         s.op == FTP_READ);
  s.block = true;
  ticks(&s, 20);
  assert(s.read_count == 2 && s.f.chunk_length == FTP_CHUNK &&
         !s.f.storage_pending && s.f.transfer_queued == FTP_CHUNK);
  s.block = false;
  ticks(&s, 40);
  assert(s.read_count == 4 && s.f.transfer_queued == s.size &&
         !strstr(s.wire, "226 Transfer complete"));
  ftp_acked(&s.f, s.size);
  ticks(&s, 4);
  assert(strstr(s.wire, "226 Transfer complete") && s.opened == s.closed);
}

static void ascii_downloads(void) {
  for (unsigned cr = 0; cr < 2; ++cr) {
    Fake s;
    init(&s);
    s.size = 2049;
    s.read_byte = cr ? '\r' : '\n';
    line(&s, "TYPE A\r\n");
    ftp_connected(&s.f);
    line(&s, "RETR /file\r\n");
    for (unsigned i = 0; !s.f.transfer_queued; ++i) {
      assert(i < 100);
      ticks(&s, 1);
    }
    assert(s.f.chunk_length == FTP_CHUNK && s.read_count == 1 &&
           !s.f.storage_pending);
    s.block = true;
    ticks(&s, 10);
    assert(s.read_count == 1 && s.f.chunk_length == FTP_CHUNK);
    s.block = false;
    ticks(&s, 60);
    assert(s.f.result.file_read == s.size && s.data_n == 2 * s.size &&
           !strstr(s.wire, "226 Transfer complete"));
    for (size_t i = 0; i < s.data_n; i += 2) {
      assert(s.data[i] == '\r' && s.data[i + 1] == (cr ? 0 : '\n'));
    }
    ftp_acked(&s.f, s.data_n - 1);
    ticks(&s, 5);
    assert(!strstr(s.wire, "226 Transfer complete"));
    ftp_acked(&s.f, 1);
    ticks(&s, 5);
    assert(strstr(s.wire, "226 Transfer complete") && s.opened == s.closed);
  }
  // Discard expanded data after cancellation, drain the owned read handle.
  Fake s;
  init(&s);
  s.size = 2049;
  s.read_byte = '\n';
  line(&s, "TYPE A\r\n");
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  while (!s.f.transfer_queued) {
    ticks(&s, 1);
  }
  line(&s, "ABOR\r\n");
  ticks(&s, 30);
  assert(s.opened == s.closed && !s.f.chunk_length && !s.f.result.transferring);
  line(&s, "SIZE /file\r\n");
  assert(strstr(s.wire, "550 Size unavailable"));
  line(&s, "REST 0\r\n");
  assert(strstr(s.wire, "504 Restart requires") && !s.f.restart);
}

static void long_progressing_transfer(void) {
  Fake s;
  init(&s);
  s.size = 80;
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  ticks(&s, 30);
  assert(s.f.transfer_queued == 80);
  for (unsigned i = 0; i < 70; ++i) {
    ftp_tick(&s.f, s.f.now + 30000);
    ftp_acked(&s.f, 1);
    assert(s.f.result.transferring && !s.f.result.aborts);
  }
  // Over 35 minutes of useful progress; inactivity still aborts promptly.
  ftp_tick(&s.f, s.f.now + 60000);
  ticks(&s, 10);
  assert(s.f.result.aborts == 1);
}

static void event_tests(void) {
  Fake s;
  FtpEvent e;
  while (ftp_event_pop(&e)) {
  }
  init(&s);
  uint64_t id = s.f.event_session;
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_CONNECTED &&
         e.session == id && !e.path[0]);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_LOGIN && e.session == id &&
         !e.path[0]);
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  ticks(&s, 30);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_DOWNLOAD_START &&
         !strcmp(e.path, "/file"));
  assert(!ftp_event_pop(&e));
  ftp_acked(&s.f, 17);
  ticks(&s, 5);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_TRANSFER_DONE &&
         e.bytes == 17 && e.transfer == FTP_TRANSFER_DOWNLOAD);
  assert(!ftp_event_pop(&e));
  line(&s, "USER user\r\nPASS private-wrong-secret\r\n");
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_LOGIN_FAILED && !e.path[0]);
  for (size_t i = 0; i + 7 <= sizeof(e); ++i) {
    assert(memcmp((const char *)&e + i, "private", 7));
  }
  line(&s, "NOOP\rX");
  ticks(&s, 10);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_MALFORMED && !e.path[0]);
  assert(ftp_event_pop(&e) && e.type == FTP_EVENT_DISCONNECTED);
  assert(!ftp_event_pop(&e));
}

static void management_tests(void) {
  Fake s;
  init(&s);
  s.f.io.manage = manage;
  const char *commands[] = {
      "MKD /new\r\n", "DELE /file\r\n", "RMD /dir\r\n", "RNFR /file\r\n"};
  for (unsigned i = 0; i < 4; ++i) {
    line(&s, commands[i]);
    ticks(&s, 8);
    assert(!s.op && strstr(s.wire, "550"));
  }
  s.c.writes = s.c.unlocked = true;
  s.n = 0;
  s.wire[0] = 0;
  line(&s, "RNTO /to\r\n");
  assert(strstr(s.wire, "503"));
  line(&s, "RNFR /file\r\n");
  ticks(&s, 8);
  assert(s.f.rename_ready);
  line(&s, "NOOP\r\n");
  assert(!s.f.rename_ready);
  line(&s, "RNFR /file\r\n");
  ticks(&s, 8);
  assert(s.f.rename_ready);
  line(&s, "RNTO /to\r\n");
  ticks(&s, 10);
  assert(!s.f.rename_ready && strstr(s.wire, "250"));
  for (unsigned i = 0; i < 3; ++i) {
    line(&s, commands[i]);
    ticks(&s, 8);
    assert(s.f.state == FTP_IDLE);
  }
  assert(strstr(s.wire, "257 \"/new\" created"));
  for (unsigned op = FTP_MKDIR; op <= FTP_RENAME; ++op) {
    init(&s);
    s.c.writes = s.c.unlocked = true;
    s.f.io.manage = manage;
    s.fail = (int)op;
    if (op == FTP_RENAME) {
      line(&s, "RNFR /file\r\n");
      ticks(&s, 8);
      line(&s, "RNTO /to\r\n");
    } else {
      line(&s, commands[op - FTP_MKDIR]);
    }
    ticks(&s, 10);
    assert(s.f.state == FTP_IDLE && strstr(s.wire, "451") &&
           !s.f.storage_pending);
    char expected[100];
    snprintf(expected,
             sizeof(expected),
             "451 Filesystem failure: %s (operation %u, result 1)\r\n",
             ftp_failure_reason(451, op, 1),
             op);
    assert(strstr(s.wire, expected) && !strstr(s.wire, "private-password"));
    assert(!s.f.failure_result && s.f.failure_op == FTP_FS_NONE);
    s.fail = 0;
    s.n = 0;
    s.wire[0] = 0;
    line(&s, "MKD /recovered\r\n");
    ticks(&s, 10);
    assert(strstr(s.wire, "257") && !strstr(s.wire, "Filesystem failure"));
  }
  // Dispatched metadata mutations drain even after loss/cancellation.
  init(&s);
  s.c.writes = s.c.unlocked = true;
  s.f.io.manage = manage;
  line(&s, "DELE /file\r\n");
  assert(s.f.storage_pending);
  line(&s, "ABOR\r\n");
  ticks(&s, 10);
  assert(strstr(s.wire, "225 Commit") && strstr(s.wire, "250"));
  line(&s, "RMD /dir\r\n");
  assert(s.f.storage_pending);
  ftp_control_lost(&s.f);
  ticks(&s, 10);
  assert(!s.f.storage_pending && ftp_session_done(&s.f));
}

static void long_storage_waits(void) {
  Fake s;
  init(&s);
  s.c.writes = s.c.unlocked = true;
  s.f.io.manage = manage;
  line(&s, "DELE /file\r\n");
  for (unsigned i = 0; s.op != FTP_DELETE; ++i) {
    assert(i < 20);
    ticks(&s, 1);
  }
  s.delay = 1;
  ftp_tick(&s.f, s.f.now + 599000);
  assert(s.f.storage_pending && !s.f.closing && !strstr(s.wire, "421"));
  ticks(&s, 5);
  assert(strstr(s.wire, "250") && s.f.state == FTP_IDLE);
  assert(s.f.result.max_fs_ms >= 599000);
  // Once storage completes, normal idle expiration resumes.
  ftp_tick(&s.f, s.f.now + 300000);
  ticks(&s, 1);
  assert(strstr(s.wire, "421"));

  for (unsigned shared = 0; shared < 2; ++shared) {
    init(&s);
    ftp_connected(&s.f);
    s.shared_storage_busy = shared;
    line(&s, "RETR /file\r\n");
    if (!shared) {
      assert(s.f.storage_pending);
      s.delay = 1;
    } else {
      assert(!s.f.storage_pending);
    }
    ftp_tick(&s.f, s.f.now + 599000);
    assert(s.f.result.transferring && !s.f.result.aborts);
    s.shared_storage_busy = false;
    ticks(&s, 30);
    assert(s.f.transfer_queued == 17 && !s.f.storage_pending);
    // Client fails to acknowledge data after storage is available again.
    // An unrelated owner must not extend a pure network wait.
    s.shared_storage_busy = true;
    ftp_tick(&s.f, s.f.now + 60000);
    assert(s.f.result.aborts);
    s.shared_storage_busy = false;
    ticks(&s, 20);
    assert(s.f.result.aborts && strstr(s.wire, "426"));
  }
  init(&s);
  s.shared_storage_busy = true;
  ftp_tick(&s.f, s.f.now + 300000);
  ticks(&s, 1);
  assert(strstr(s.wire, "421"));  // Idle clients do not inherit peer waits.

  init(&s);
  s.c.writes = s.c.unlocked = true;
  s.f.io.manage = manage;
  line(&s, "DELE /file\r\n");
  while (s.op != FTP_DELETE) {
    ticks(&s, 1);
  }
  s.delay = 1;
  ftp_control_lost(&s.f);
  ftp_tick(&s.f, s.f.now + 599000);
  assert(s.f.storage_pending && !ftp_session_done(&s.f));
  ticks(&s, 10);
  assert(!s.f.storage_pending && ftp_session_done(&s.f));
}

static void paths(void) {
  char p[FTP_PATH];
  assert(ftp_path("/a/b", "../c d", p) && !strcmp(p, "/a/c d"));
  const char *bad[] = {"../outside",
                       "/../outside",
                       "/.. /outside",
                       "/a/../../x",
                       "sdmc:/x",
                       "/a\\..\\x",
                       "/a./x",
                       "/a /x",
                       "/a\rX",
                       "/a\"x",
                       "/a?x"};
  for (unsigned i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
    assert(!ftp_path("/", bad[i], p));
  }
  assert(ftp_path("/", "/%2e%2e/x", p) && !strcmp(p, "/%2e%2e/x"));
  assert(ftp_path(
      "/", "/FTP~1/file", p)); /* FAT alias remains inside fixed root. */
  assert(ftp_path("/a", "/a/./b//../c", p) && !strcmp(p, "/a/c"));
  char unicode[FTP_NAME + 5];
  for (unsigned i = 0; i < 255; ++i) {
    memcpy(unicode + 3 * i, "日", 3);
  }
  unicode[765] = 0;
  assert(ftp_name(unicode) && ftp_path("/", unicode, p));
  memcpy(unicode + 765, "日", 4);
  assert(!ftp_name(unicode));
  for (unsigned i = 0; i < 127; ++i) {
    memcpy(unicode + 4 * i, "😀", 4);
  }
  unicode[508] = 'a';
  unicode[509] = 0;
  assert(ftp_name(unicode));
  unicode[509] = 'b';
  unicode[510] = 0;
  assert(!ftp_name(unicode));
  char deep[FTP_PATH + 1];
  for (unsigned i = 0; i < FTP_PATH - 1; ++i) {
    deep[i] = i % 2 ? 'a' : '/';
  }
  deep[FTP_PATH - 2] = 'b';
  deep[FTP_PATH - 1] = 0;
  assert(ftp_path("/", deep, p) && strlen(p) == FTP_PATH - 1);
  deep[FTP_PATH - 1] = 'c';
  deep[FTP_PATH] = 0;
  assert(!ftp_path("/", deep, p));
  char max[258];
  memset(max, 'x', sizeof(max));
  max[257] = 0;
  assert(!ftp_path("/", max, p));
}

static void config(void) {
  const char *base =
      "schema=m4-v1\nmode=ftp\nexport_root=sd:/ftp/"
      "\nusername=user\npassword=private-password\nport=2121\npassive_first="
      "50010\npassive_last=50073\nmax_sessions=";
  char p[512];
  FtpConfig c;
  for (unsigned n = 0; n < 34; ++n) {
    snprintf(p, sizeof(p), "%s%u\n", base, n);
    assert(ftp_config((void *)p, strlen(p), &c) == (n > 0 && n <= 32));
  }
  snprintf(p, sizeof(p), "%s4\nusername=other\n", base);
  assert(!ftp_config((void *)p, strlen(p), &c));
  for (unsigned i = 0; i < sizeof(c); ++i) {
    assert(!((uint8_t *)&c)[i]);
  }
}

static void control_compatibility(void) {
  Fake s;
  init(&s);
  line(&s, "type a n\n");
  assert(!s.f.binary && strstr(s.wire, "200"));
  line(&s, "type l 8\n");
  assert(s.f.binary);
  s.n = 0;
  s.wire[0] = 0;
  line(&s, "mode s\r\nstru f\r\nALLO 123 R 456\r\nXPWD\r\n");
  assert(!strcmp(
      s.wire,
      "200 OK\r\n200 OK\r\n202 Preallocation unnecessary\r\n257 \"/\"\r\n"));
  line(&s, "TYPE l 7\r\n");
  assert(s.f.binary && strstr(s.wire, "504"));
  s.directory = true;
  line(&s, "xcwd / Leading Space\r\n");
  ticks(&s, 10);
  assert(!strcmp(s.f.cwd, "/ Leading Space"));
  line(&s, "xcup\r\n");
  ticks(&s, 10);
  assert(!strcmp(s.f.cwd, "/"));
  line(&s, "LIST -al\r\n");
  assert(!strcmp(s.f.path, "/-al"));
  ftp_stop(&s.f);
  ticks(&s, 20);
  // Decode framing at every split, including negotiation inserted within a
  // command and between CR/LF. Refusal bytes precede the ordinary reply.
  const uint8_t framed[] = {'N', 255, 251, 1,   'O', 255,  250, 1,   255, 255,
                            7,   255, 240, 'O', 'P', '\r', 255, 254, 3,   '\n'};
  for (size_t split = 0; split <= sizeof(framed); ++split) {
    init(&s);
    size_t pos = 0;
    unsigned bound = 0;
    while (pos < sizeof(framed)) {
      assert(++bound < 100);
      size_t end = pos < split ? split : sizeof(framed);
      pos += ftp_feed(&s.f, framed + pos, end - pos);
      ticks(&s, 1);
    }
    ticks(&s, 3);
    const uint8_t expected[] = {
        255, 254, 1, '2', '0', '0', ' ', 'O', 'K', '\r', '\n'};
    assert(s.n == sizeof(expected) &&
           !memcmp(s.wire, expected, sizeof(expected)) &&
           !s.f.result.malformed);
  }
  init(&s);
  const uint8_t negotiation[] = {255, 253, 0};
  for (unsigned i = 0; i < 3; ++i) {
    assert(ftp_feed(&s.f, negotiation + i, 1) == 1);
    ticks(&s, 1);
  }
  const uint8_t refused[] = {255, 252, 0};
  assert(s.n == 3 && !memcmp(s.wire, refused, 3));
  init(&s);
  s.block = true;
  assert(ftp_feed(&s.f, negotiation, 3) == 3);
  assert(!ftp_feed(&s.f, (void *)"NOOP\n", 5));
  s.block = false;
  ticks(&s, 2);
  line(&s, "NOOP\n");
  assert(s.n == 11 && !memcmp(s.wire, refused, 3) &&
         !memcmp(s.wire + 3, "200 OK\r\n", 8));
  init(&s);
  const uint8_t literal[] = {255, 255, '\r', '\n'};
  assert(ftp_feed(&s.f, literal, sizeof(literal)) == sizeof(literal));
  ticks(&s, 5);
  assert(s.f.result.malformed == 1 &&
         s.f.closing); /* Decoded 0xff is not UTF-8. */
  init(&s);
  const uint8_t sb[] = {255, 250};
  assert(ftp_feed(&s.f, sb, 2) == 2);
  uint8_t over[FTP_LINE + 1];
  memset(over, 'x', sizeof(over));
  assert(ftp_feed(&s.f, over, sizeof(over)) == sizeof(over));
  ticks(&s, 5);
  assert(s.f.result.malformed == 1);
  // Telnet IP/DM before ABOR, one byte per call; connection survives.
  init(&s);
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  ticks(&s, 30);
  const uint8_t abort[] = {255, 244, 255, 242, 'A', 'B', 'O', 'R', '\r', '\n'};
  for (size_t i = 0; i < sizeof(abort); ++i) {
    assert(ftp_feed(&s.f, abort + i, 1) == 1);
    ticks(&s, 1);
  }
  ticks(&s, 20);
  assert(strstr(s.wire, "426 Transfer aborted\r\n226 Abort complete") &&
         !s.f.closing && !s.f.result.malformed);
  line(&s, "NOOP\n");
  assert(strstr(s.wire, "200 OK"));
}

static void orderly_quit(void) {
  Fake s;
  init(&s);
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  while (s.op != FTP_OPEN) {
    ticks(&s, 1);
  }
  line(&s, "QUIT\r\n");
  ticks(&s, 30);
  assert(s.f.quit_pending && !s.f.closing && s.f.transfer_queued == 17 &&
         !strstr(s.wire, "221"));
  assert(!ftp_feed(&s.f, (void *)"DELE /ignored\r\n", 15));
  ftp_acked(&s.f, 17);
  ticks(&s, 10);
  assert(strstr(s.wire, "226 Transfer complete\r\n221 Goodbye\r\n") &&
         ftp_session_done(&s.f) && s.opened == s.closed);
  init(&s);
  line(&s, "RETR /file\r\n");
  line(&s, "QUIT\r\n");
  ftp_tick(&s.f, s.f.now + 15000);
  ticks(&s, 20);
  assert(strstr(s.wire, "425 Cannot open data connection\r\n221 Goodbye\r\n") &&
         ftp_session_done(&s.f));
  init(&s);
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  line(&s, "QUIT\r\n");
  ticks(&s, 30);
  ftp_tick(&s.f, s.f.now + 60000);
  ticks(&s, 20);
  assert(strstr(s.wire, "426 Data transfer interrupted\r\n221 Goodbye\r\n") &&
         ftp_session_done(&s.f));
  init(&s);
  line(&s, "QUIT\r\n");
  ticks(&s, 5);
  assert(ftp_session_done(&s.f) && strstr(s.wire, "221"));
}

// Refresh both metadata paths on one live connection as local protection
// changes. RDO applies differently to deletion, rename and directory children.
static void permission_fact_tests(void) {
  const struct {
    bool directory;
    bool read_only;
    const char *unlocked;
  } cases[] = {{false, false, "adfrw"},
               {false, true, "fr"},
               {true, false, "cdeflmp"},
               {true, true, "ceflmp"}};
  for (unsigned index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
    Fake fake;
    init(&fake);
    fake.entry.read_only = cases[index].read_only;
    strcpy(fake.entry.name, "child");
    for (unsigned phase = 0; phase < 5; ++phase) {
      // Disabled, locked, unlocked, relocked, then disabled while unlocked.
      fake.c.writes = phase > 0 && phase < 4;
      fake.c.unlocked = phase == 2 || phase == 4;
      const char *permissions = phase == 2               ? cases[index].unlocked
                                : cases[index].directory ? "el"
                                                         : "r";
      char expected[64];
      snprintf(expected, sizeof(expected), "perm=%s; /child\r\n", permissions);
      fake.directory = cases[index].directory;
      fake.n = 0;
      fake.wire[0] = 0;
      line(&fake, "MLST /child\r\n");
      ticks(&fake, 12);
      assert(strstr(fake.wire, expected));
      fake.directory = true;  // MLSD stats the parent, then emits the child.
      fake.entry.directory = cases[index].directory;
      fake.dir_next = 0;
      fake.data_n = 0;
      fake.data[0] = 0;
      line(&fake, "EPSV\r\n");
      ftp_connected(&fake.f);
      line(&fake, "MLSD /\r\n");
      ticks(&fake, 30);
      snprintf(expected, sizeof(expected), "perm=%s; child\r\n", permissions);
      assert(strstr(fake.data, expected));
      ftp_acked(&fake.f, fake.data_n);
      ticks(&fake, 8);
      assert(fake.f.state == FTP_IDLE);
    }
    ftp_stop(&fake.f);
    ticks(&fake, 10);
  }
  Fake fake;
  init(&fake);
  fake.directory = true;
  fake.c.writes = fake.c.unlocked = true;
  line(&fake, "MLST /\r\n");
  ticks(&fake, 12);
  assert(strstr(fake.wire, "perm=celmp; /\r\n"));
  // Every fact plus a maximum-length UTF-8 leaf must fit without truncation.
  fake.entry.has_time = true;
  assert(ftp_calendar(2024, 2, 29, 23, 59, 58, &fake.entry.modified));
  fake.entry.size = UINT32_MAX;
  for (unsigned index = 0; index < 255; ++index) {
    memcpy(fake.entry.name + index * 3, "日", 3);
  }
  fake.entry.name[765] = 0;
  ftp_connected(&fake.f);
  line(&fake, "MLSD /\r\n");
  ticks(&fake, 30);
  assert(
      strstr(fake.data,
             "type=file;size=4294967295;modify=20240229235958;perm=adfrw; "));
  assert(strstr(fake.data, fake.entry.name));
  assert(!strcmp(fake.data + fake.data_n - 2, "\r\n"));
  ftp_acked(&fake.f, fake.data_n);
  ticks(&fake, 8);
  assert(strstr(fake.wire, "226 Transfer complete"));
  ftp_stop(&fake.f);
  ticks(&fake, 10);
}

static void listing_tests(void) {
  Fake s;
  init(&s);
  ftp_connected(&s.f);
  s.entry.has_time = s.entry.has_clock = true;
  assert(ftp_calendar(2026, 10, 15, 12, 0, 0, &s.entry.observed_at));
  assert(ftp_calendar(2026, 10, 10, 15, 23, 0, &s.entry.modified));
  s.c.timezone_offset_minutes = -420;
  line(&s, "LIST /dir/file with spaces\r\n");
  ticks(&s, 20);
  assert(strstr(
      s.data,
      "-r--r--r-- 1 ftp ftp            17 Oct 10 08:23 file with spaces\r\n"));
  assert(s.dir_open == 0 && !strstr(s.wire, "226 Transfer complete"));
  ftp_acked(&s.f, s.data_n);
  ticks(&s, 5);
  assert(strstr(s.wire, "226 Transfer complete"));
  // Permissions and UTC/local date boundaries, including unknown clocks.
  for (unsigned mode = 0; mode < 5; ++mode) {
    init(&s);
    ftp_connected(&s.f);
    s.c.writes = true;
    s.c.unlocked = mode != 0;
    s.entry.read_only = mode == 2;
    s.entry.has_time = true;
    assert(ftp_calendar(2024, 1, 2, 0, 30, 0, &s.entry.modified));
    s.c.timezone_offset_minutes = -60;
    s.entry.has_clock = mode != 3;
    assert(ftp_calendar(2026, 10, 15, 0, 0, 0, &s.entry.observed_at));
    if (mode == 4) {
      s.entry.modified = s.entry.observed_at + 3601;
    }
    line(&s, "LIST /-al\r\n");
    ticks(&s, 20);
    assert(
        strstr(s.data, mode == 0 || mode == 2 ? "-r--r--r--" : "-rw-rw-rw-"));
    assert(strstr(s.data, mode == 4 ? "Oct 15  2026 -al" : "Jan  1  2024 -al"));
    ftp_stop(&s.f);
    ticks(&s, 10);
  }
  // A directory still lists its contents; traverse bits survive locked writes.
  // A long UTF-8 leaf is never shortened, including during data backpressure.
  init(&s);
  s.directory = true;
  s.entry.directory = true;
  s.entry.read_only = true;
  for (unsigned i = 0; i < 255; ++i) {
    memcpy(s.entry.name + 3 * i, "日", 3);
  }
  s.entry.name[765] = 0;
  line(&s, "LIST /dir\r\n");
  ticks(&s, 15);
  assert(s.dir_open == 1 && !s.dir_next);
  ftp_connected(&s.f);
  s.block = true;
  ticks(&s, 10);
  assert(s.f.chunk_length && !s.data_n);
  s.block = false;
  ticks(&s, 15);
  assert(strstr(s.data, "dr-xr-xr-x") && strstr(s.data, s.entry.name) &&
         s.dir_close == 1);
  ftp_acked(&s.f, s.data_n);
  ticks(&s, 5);
  assert(strstr(s.wire, "226 Transfer complete"));
  init(&s);
  s.directory = true;
  s.entry.directory = true;
  s.c.writes = s.c.unlocked = true;
  strcpy(s.entry.name, "child");
  ftp_connected(&s.f);
  line(&s, "LIST /dir\r\n");
  ticks(&s, 30);
  assert(strstr(s.data, "drwxrwxrwx"));
  ftp_stop(&s.f);
  ticks(&s, 10);
  init(&s);
  ftp_connected(&s.f);
  line(&s, "NLST /nested/file name\r\n");
  ticks(&s, 20);
  assert(!strcmp(s.data, "file name\r\n"));
  ftp_stop(&s.f);
  ticks(&s, 10);
  init(&s);
  ftp_connected(&s.f);
  line(&s, "MLSD /file\r\n");
  ticks(&s, 20);
  assert(strstr(s.wire, "550") && !s.data_n && !s.dir_open &&
         !s.f.passive_port);
  // Cancel an outstanding listing STAT: no data or 150 after cancellation.
  init(&s);
  line(&s, "LIST /file\r\n");
  assert(s.op == FTP_STAT);
  line(&s, "ABOR\r\n");
  ticks(&s, 20);
  assert(!s.data_n && !s.f.storage_pending &&
         strstr(s.wire, "226 Abort complete") && !strstr(s.wire, "150"));
  // Invalid backend calendar values must not overflow.
  init(&s);
  s.entry.has_time = true;
  s.entry.modified = INT64_MAX;
  s.c.timezone_offset_minutes = 840;
  ftp_connected(&s.f);
  line(&s, "LIST /file\r\n");
  ticks(&s, 20);
  assert(strstr(s.data, "??? ?? ????"));
  ftp_stop(&s.f);
  ticks(&s, 10);
}

// Hold accepted jobs across ABOR so cancellation is tested before the backend
// publishes completion, rather than accidentally after an ordinary reply.
static void metadata_abort_tests(void) {
  const char *commands[] = {"SIZE /file\r\n",
                            "MDTM /file\r\n",
                            "MLST /file\r\n",
                            "CWD /directory\r\n",
                            "RNFR /file\r\n"};
  for (unsigned index = 0; index < sizeof(commands) / sizeof(commands[0]);
       ++index) {
    Fake fake;
    init(&fake);
    fake.c.writes = fake.c.unlocked = true;
    fake.f.io.manage = manage;
    fake.directory = index == 3;
    line(&fake, commands[index]);
    assert(fake.op == FTP_STAT && fake.f.storage_pending);
    fake.delay = 100;
    line(&fake, "ABOR\r\n");
    assert(fake.f.storage_pending && fake.op == FTP_STAT);
    assert(fake.jobs_started == 1 && fake.jobs_completed == 0);
    assert(!strstr(fake.wire, "226 Abort complete"));
    fake.delay = 0;
    ticks(&fake, 10);
    assert(fake.jobs_completed == 1 && !fake.f.storage_pending);
    assert(fake.f.state == FTP_IDLE && !strcmp(fake.f.cwd, "/"));
    assert(!fake.f.rename_ready && !fake.f.rename_pending);
    assert(strstr(fake.wire, "426 Transfer aborted\r\n226 Abort complete"));
    assert(!strstr(fake.wire, "213 ") && !strstr(fake.wire, "250 ") &&
           !strstr(fake.wire, "350 "));
    line(&fake, "NOOP\r\n");
    assert(strstr(fake.wire, "200 OK"));
  }
}

static void management_abort_boundary_tests(void) {
  const char *commands[] = {"MKD /new\r\n",
                            "DELE /file\r\n",
                            "RMD /directory\r\n",
                            "RNTO /destination\r\n"};
  const FtpOp operations[] = {FTP_MKDIR, FTP_DELETE, FTP_RMDIR, FTP_RENAME};
  // Before acceptance, ABOR cancels without submitting a mutation. After
  // acceptance, it must report that commit is in progress and drain that job
  // exactly once, including its eventual filesystem failure.
  for (unsigned index = 0; index < sizeof(commands) / sizeof(commands[0]);
       ++index) {
    for (unsigned scenario = 0; scenario < 3; ++scenario) {
      Fake fake;
      init(&fake);
      fake.c.writes = fake.c.unlocked = true;
      fake.f.io.manage = manage;
      if (operations[index] == FTP_RENAME) {
        line(&fake, "RNFR /file\r\n");
        ticks(&fake, 10);
        assert(fake.f.rename_ready);
      }
      fake.n = 0;
      fake.wire[0] = 0;
      unsigned started = fake.jobs_started;
      unsigned completed = fake.jobs_completed;
      fake.shared_storage_busy = scenario == 0;
      fake.fail = scenario == 2 ? (int)operations[index] : 0;
      line(&fake, commands[index]);
      if (scenario == 0) {
        assert(!fake.f.storage_pending && fake.jobs_started == started);
      } else {
        assert(fake.f.storage_pending && fake.op == operations[index]);
        fake.delay = 100;
      }
      line(&fake, "ABOR\r\n");
      if (scenario == 0) {
        fake.shared_storage_busy = false;
        ticks(&fake, 10);
        assert(fake.jobs_started == started &&
               fake.jobs_completed == completed);
        assert(strstr(fake.wire, "226 Abort complete"));
        assert(!strstr(fake.wire, "Commit already in progress"));
      } else {
        assert(fake.f.storage_pending && fake.op == operations[index]);
        assert(fake.jobs_started == started + 1 &&
               fake.jobs_completed == completed);
        assert(strstr(fake.wire, "225 Commit already in progress"));
        assert(!strstr(fake.wire, "226 Abort complete"));
        fake.delay = 0;
        ticks(&fake, 10);
        assert(fake.jobs_started == started + 1 &&
               fake.jobs_completed == completed + 1);
        assert(fake.f.result.fs_errors == (scenario == 2));
        const char *success = index == 0 ? "257 " : "250 ";
        if (scenario == 2) {
          assert(strstr(fake.wire, "451 Filesystem failure") &&
                 !strstr(fake.wire, success));
        } else {
          assert(strstr(fake.wire, success));
        }
      }
      assert(!fake.f.storage_pending && fake.f.state == FTP_IDLE);
      line(&fake, "NOOP\r\n");
      assert(strstr(fake.wire, "200 OK"));
    }
  }
}

static void abort_close_failure_test(void) {
  Fake fake;
  init(&fake);
  ftp_connected(&fake.f);
  line(&fake, "RETR /file\r\n");
  for (unsigned attempt = 0; attempt < 20 && fake.op != FTP_READ; ++attempt) {
    ticks(&fake, 1);
  }
  assert(fake.op == FTP_READ && fake.opened == 1);
  fake.delay = 100;
  line(&fake, "ABOR\r\n");
  assert(fake.op == FTP_READ && fake.f.storage_pending && !fake.closed);
  fake.fail = FTP_CLOSE;
  fake.delay = 0;
  ticks(&fake, 20);
  assert(fake.closed == 1 && !fake.f.file && !fake.f.storage_pending);
  assert(!fake.f.connected && !fake.f.passive_port && !fake.data_n);
  assert(fake.f.result.fs_errors == 1 && fake.f.result.io_errors == 1);
  assert(strstr(fake.wire, "451 Filesystem failure"));
  assert(!strstr(fake.wire, "226 Abort complete") &&
         !strstr(fake.wire, "226 Transfer complete"));
  line(&fake, "NOOP\r\n");
  assert(strstr(fake.wire, "200 OK"));
}

static void timestamp_abort_tests(void) {
  for (unsigned scenario = 0; scenario < 3; ++scenario) {
    Fake fake;
    init(&fake);
    fake.c.writes = fake.c.unlocked = true;
    fake.f.io.set_time = set_time;
    fake.shared_storage_busy = scenario == 0;
    fake.fail = scenario == 2 ? FTP_SET_TIME : 0;
    line(&fake, "MFMT 20240101000000 /file\r\n");
    if (scenario != 0) {
      assert(fake.op == FTP_SET_TIME && fake.f.storage_pending);
      fake.delay = 100;
    }
    line(&fake, "ABOR\r\n");
    if (scenario == 0) {
      fake.shared_storage_busy = false;
      ticks(&fake, 10);
      assert(!fake.jobs_started && !fake.jobs_completed);
      assert(strstr(fake.wire, "226 Abort complete"));
    } else {
      assert(fake.f.storage_pending && !fake.jobs_completed);
      assert(strstr(fake.wire, "225 Commit already in progress"));
      fake.delay = 0;
      ticks(&fake, 10);
      assert(fake.jobs_started == 1 && fake.jobs_completed == 1);
      assert(strstr(fake.wire,
                    scenario == 2 ? "451 Filesystem failure"
                                  : "213 Modify=20240101000000"));
      assert(!strstr(fake.wire, "226 Abort complete"));
    }
    assert(fake.f.state == FTP_IDLE && !fake.f.storage_pending);
  }
}

static void download_restart_tests(void) {
  const uint32_t offsets[] = {0, 1, 16, 17, 18};
  for (unsigned index = 0; index < sizeof(offsets) / sizeof(offsets[0]);
       ++index) {
    Fake fake;
    init(&fake);
    fake.size = 17;
    fake.patterned_read = true;
    fake.f.io.seek = seek_file;
    char command[80];
    snprintf(command,
             sizeof(command),
             "REST %lu\r\nRETR /file\r\n",
             (unsigned long)offsets[index]);
    ftp_connected(&fake.f);
    line(&fake, command);
    ticks(&fake, 40);
    if (offsets[index] > 17) {
      assert(strstr(fake.wire, "554") && !fake.opened && !fake.seeks);
      assert(!fake.data_n && !strstr(fake.wire, "226 Transfer complete"));
    } else {
      assert(fake.seeks == (offsets[index] != 0));
      assert(fake.f.download_total == 17 - offsets[index]);
      assert(fake.data_n == 17 - offsets[index]);
      for (size_t byte = 0; byte < fake.data_n; ++byte) {
        assert((uint8_t)fake.data[byte] == offsets[index] + byte);
      }
      ftp_acked(&fake.f, fake.data_n);
      ticks(&fake, 5);
      assert(strstr(fake.wire, "226 Transfer complete"));
      assert(fake.closed == 1 && !fake.f.file);
    }
  }
  // A missing callback is unsupported functionality, not transient owner
  // contention. Reject promptly without opening a file or retaining sockets.
  Fake fake;
  init(&fake);
  ftp_connected(&fake.f);
  line(&fake, "REST 1\r\nRETR /file\r\n");
  ticks(&fake, 10);
  assert(strstr(fake.wire, "504 Download restart unavailable"));
  assert(!fake.jobs_started && !fake.opened && !fake.data_n);
  assert(!fake.f.storage_pending && !fake.f.storage_waiting &&
         !fake.f.connected && !fake.f.passive_port);
  // REST is consumed by the failed command; ordinary RETR still works.
  line(&fake, "EPSV\r\n");
  ftp_connected(&fake.f);
  line(&fake, "RETR /file\r\n");
  ticks(&fake, 30);
  assert(fake.data_n == 17 && !fake.seeks);
  ftp_acked(&fake.f, 17);
  ticks(&fake, 5);
  assert(strstr(fake.wire, "226 Transfer complete"));

  // Busy ownership must still retry a supported seek, without reading from
  // offset zero or accepting a second job while the seek remains pending.
  init(&fake);
  fake.size = 17;
  fake.patterned_read = true;
  fake.f.io.seek = seek_file;
  ftp_connected(&fake.f);
  line(&fake, "REST 1\r\nRETR /file\r\n");
  for (unsigned attempt = 0; attempt < 20 && fake.op != FTP_OPEN; ++attempt) {
    ticks(&fake, 1);
  }
  assert(fake.op == FTP_OPEN);
  fake.shared_storage_busy = true;
  ticks(&fake, 10);
  assert(fake.f.state == FTP_RETR_SEEK && !fake.seeks && !fake.data_n);
  assert(fake.f.storage_waiting && !fake.f.storage_pending);
  fake.shared_storage_busy = false;
  ticks(&fake, 1);
  assert(fake.op == FTP_SEEK && fake.seeks == 1);
  fake.delay = 100;
  ticks(&fake, 10);
  assert(fake.seeks == 1 && !fake.data_n && fake.f.storage_pending);
  fake.delay = 0;
  ticks(&fake, 30);
  assert(fake.data_n == 16 && (uint8_t)fake.data[0] == 1);
  ftp_acked(&fake.f, 16);
  ticks(&fake, 5);
  assert(strstr(fake.wire, "226 Transfer complete") && fake.closed == 1);

  init(&fake);
  fake.f.io.seek = seek_file;
  fake.fail = FTP_SEEK;
  ftp_connected(&fake.f);
  line(&fake, "REST 1\r\nRETR /file\r\n");
  ticks(&fake, 30);
  assert(fake.seeks == 1 && fake.closed == 1 && !fake.data_n);
  assert(strstr(fake.wire, "451 Filesystem failure") &&
         !strstr(fake.wire, "150 Opening") &&
         !strstr(fake.wire, "226 Transfer complete"));
}

static void acknowledgement_and_close_pressure_tests(void) {
  Fake fake;
  init(&fake);
  ftp_connected(&fake.f);
  line(&fake, "RETR /file\r\n");
  ticks(&fake, 30);
  ftp_acked(&fake.f, 16);
  assert(fake.f.result.acked == 16);
  // Reject an ACK beyond queued bytes without incrementing counters or
  // reporting successful completion; the control session remains usable.
  ftp_acked(&fake.f, 2);
  ticks(&fake, 10);
  assert(fake.f.result.acked == 16 && !fake.f.result.transfers);
  assert(!fake.f.connected && !fake.f.storage_pending && fake.closed == 1);
  assert(strstr(fake.wire, "426") &&
         !strstr(fake.wire, "226 Transfer complete"));
  line(&fake, "NOOP\r\n");
  assert(strstr(fake.wire, "200 OK"));

  for (unsigned expires = 0; expires < 2; ++expires) {
    init(&fake);
    ftp_connected(&fake.f);
    line(&fake, "RETR /file\r\n");
    ticks(&fake, 30);
    fake.close_blocked = true;
    ftp_acked(&fake.f, 17);
    ticks(&fake, 10);
    assert(fake.close_attempts >= 10 && fake.f.connected);
    assert(!fake.f.result.transfers && !strstr(fake.wire, "226"));
    if (expires) {
      ftp_tick(&fake.f, fake.f.now + 60001);
      ticks(&fake, 5);
      assert(fake.killed && !fake.f.connected && !fake.f.result.transfers);
      assert(strstr(fake.wire, "426") && !strstr(fake.wire, "226"));
    } else {
      fake.close_blocked = false;
      ticks(&fake, 5);
      assert(fake.f.result.transfers == 1 && !fake.f.connected);
      assert(strstr(fake.wire, "226 Transfer complete"));
    }
    assert(fake.closed == 1 && !fake.f.storage_pending);
  }
}

static void error_reply_tests(void) {
  const int errors[] = {FTP_UPLOAD_MISSING, FTP_FS_DENIED, FTP_FS_BUSY, 1};
  const char *codes[] = {"550 Filesystem failure",
                         "550 Filesystem failure",
                         "450 Filesystem failure",
                         "451 Filesystem failure"};
  for (unsigned op = FTP_STAT; op <= FTP_DIROPEN; ++op) {
    if (op != FTP_STAT && op != FTP_OPEN && op != FTP_DIROPEN) {
      continue;
    }
    for (unsigned e = 0; e < 4; ++e) {
      Fake s;
      init(&s);
      s.fail = (int)op;
      s.fail_result = errors[e];
      s.directory = op == FTP_DIROPEN;
      ftp_connected(&s.f);
      line(&s, op == FTP_DIROPEN ? "LIST /dir\r\n" : "RETR /file\r\n");
      ticks(&s, 40);
      assert(strstr(s.wire, codes[e]) &&
             !strstr(s.wire, "226 Transfer complete") && !s.f.passive_port &&
             !s.f.storage_pending);
      assert(s.f.result.io_errors == (e == 3));
      const char *reasons[] = {
          "File or folder not found", "Access denied", "File busy", "SD error"};
      assert(strstr(s.wire, reasons[e]) && !strstr(s.wire, "private-password"));
      s.fail = 0;
      line(&s, "NOOP\r\n");
      assert(strstr(s.wire, "200 OK"));
    }
  }
}

// Public commands may bypass login, but none except session control may bypass
// an outstanding operation. Run through the real input parser, not handlers.
static void command_gate_order_tests(void) {
  static const struct {
    const char *command;
    const char *unauthenticated_reply;
  } cases[] = {
      {"USER user\r\n", "331 "},
      {"PASS private-password\r\n", "530 "},
      {"FEAT\r\n", "211-"},
      {"SYST\r\n", "215 "},
      {"AUTH TLS\r\n", "502 "},
      {"TYPE A\r\n", "530 "},
      {"OPTS MLST Size;\r\n", "530 "},
      {"REST 9\r\n", "530 "},
      {"EPSV\r\n", "530 "},
      {"MFMT bad /file\r\n", "530 "},
      {"MKD /new\r\n", "530 "},
      {"UNKNOWN\r\n", "530 "},
  };
  for (unsigned index = 0; index < sizeof(cases) / sizeof(*cases); ++index) {
    Fake fake;
    init(&fake);
    line(&fake, "USER wrong\r\n");
    assert(!fake.f.result.authenticated);
    fake.n = 0;
    fake.wire[0] = 0;
    line(&fake, cases[index].command);
    assert(!strncmp(fake.wire, cases[index].unauthenticated_reply, 4));
    assert(!fake.jobs_started && !fake.f.restart);

    init(&fake);
    line(&fake, "SIZE /file\r\n");
    assert(fake.f.storage_pending && fake.op == FTP_STAT);
    fake.delay = 1000;
    unsigned jobs = fake.jobs_started;
    uint16_t passive_port = fake.f.passive_port;
    unsigned facts = fake.f.facts;
    line(&fake, cases[index].command);
    assert(!strcmp(fake.wire, "450 Operation in progress\r\n"));
    assert(fake.jobs_started == jobs && !fake.jobs_completed);
    assert(fake.f.storage_pending && fake.op == FTP_STAT);
    assert(fake.f.result.authenticated && fake.f.binary && !fake.f.restart);
    assert(fake.f.passive_port == passive_port && fake.f.facts == facts);
    // NOOP is handled before the busy gate and must leave the accepted job
    // live.
    line(&fake, "NOOP\r\n");
    assert(strstr(fake.wire, "200 OK\r\n") && fake.f.storage_pending);
    fake.delay = 0;
    ticks(&fake, 10);
    assert(fake.jobs_completed == 1 && fake.f.state == FTP_IDLE);
  }
}

static void command_token_consumption_tests(void) {
  const char *intervening[] = {"NOOP\r\n",
                               "FEAT\r\n",
                               "OPTS UTF8 ON\r\n",
                               "TYPE I\r\n",
                               "EPSV\r\n",
                               "MFMT bad /file\r\n",
                               "USER user\r\n",
                               "NO0P\r\n"};
  for (unsigned index = 0; index < sizeof(intervening) / sizeof(*intervening);
       ++index) {
    Fake fake;
    init(&fake);
    line(&fake, "REST 9\r\n");
    assert(fake.f.restart == 9);
    line(&fake, intervening[index]);
    assert(!fake.f.restart);

    init(&fake);
    fake.c.writes = fake.c.unlocked = true;
    fake.f.io.manage = manage;
    fake.f.io.set_time = set_time;
    line(&fake, "RNFR /file\r\n");
    ticks(&fake, 10);
    assert(fake.f.rename_ready);
    unsigned completed = fake.jobs_completed;
    line(&fake, intervening[index]);
    assert(!fake.f.rename_ready && !fake.f.rename_pending);
    fake.n = 0;
    fake.wire[0] = 0;
    line(&fake, "RNTO /other\r\n");
    assert(
        !strncmp(fake.wire, fake.f.result.authenticated ? "503 " : "530 ", 4));
    assert(fake.jobs_completed == completed && !fake.f.storage_pending);
  }
}

static void metadata_relock_tests(void) {
  const char *commands[] = {"MKD /new\r\n",
                            "DELE /file\r\n",
                            "RMD /dir\r\n",
                            "MFMT 20261010142330 /file\r\n",
                            "RNTO /target\r\n"};
  for (unsigned i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
    Fake s;
    init(&s);
    s.c.writes = s.c.unlocked = true;
    s.f.io.manage = manage;
    s.f.io.set_time = set_time;
    if (i == 4) {
      line(&s, "RNFR /file\r\n");
      ticks(&s, 8);
      assert(s.f.rename_ready);
    }
    s.shared_storage_busy = true;
    line(&s, commands[i]);
    assert(s.write_authorized && !s.op);
    s.c.unlocked = false;
    s.shared_storage_busy = false;
    ticks(&s, 12);
    assert(s.f.state == FTP_IDLE && !s.write_authorized);
    unsigned jobs = s.jobs_started;
    s.n = 0;
    s.wire[0] = 0;
    line(&s, commands[i]);
    ticks(&s, 12);
    assert(strstr(s.wire, "550 Writes disabled") && s.jobs_started == jobs);
  }
  Fake s;
  init(&s);
  s.c.writes = s.c.unlocked = true;
  s.f.io.manage = manage;
  line(&s, "RNFR /file\r\n");
  ticks(&s, 8);
  assert(s.f.rename_ready && !s.write_authorized);
  s.c.unlocked = false;
  unsigned jobs = s.jobs_started;
  line(&s, "RNTO /target\r\n");
  ticks(&s, 8);
  assert(s.jobs_started == jobs && !s.write_authorized);
  assert(strstr(s.wire, "550 Writes disabled"));
}

// Expected digest of the fake's patterned file contents.
static void pattern_digest(uint32_t length, char text[65]) {
  static uint8_t contents[8 * FTP_CHUNK];
  uint8_t digest[32];
  assert(length <= sizeof(contents));
  for (uint32_t index = 0; index < length; ++index) {
    contents[index] = (uint8_t)(index % 251);
  }
  assert(sha256_hash(contents, length, digest));
  for (unsigned i = 0; i < 32; ++i) {
    snprintf(text + 2 * i, 3, "%02x", digest[i]);
  }
}

static void hash_run(Fake *s, const char *command) {
  s->n = 0;
  s->wire[0] = 0;
  line(s, command);
  for (unsigned bound = 0; s->f.state != FTP_IDLE || s->f.reply_length;
       ++bound) {
    assert(bound < 400);
    ticks(s, 1);
  }
  ticks(s, 2);
}

static void hash_tests(void) {
  char digest[65], expected[256];
  Fake s;
  // Whole-file digests need no data connection and ignore TYPE. Sizes cover
  // a short final chunk, an exact chunk multiple and an empty file.
  const uint32_t sizes[] = {17, FTP_CHUNK, 2 * FTP_CHUNK + 17, 0};
  for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
    for (unsigned ascii = 0; ascii < 2; ++ascii) {
      init(&s);
      s.patterned_read = true;
      s.size = sizes[i];
      s.empty_file = !sizes[i];
      if (ascii) {
        line(&s, "TYPE A\r\n");
      }
      pattern_digest(sizes[i], digest);
      hash_run(&s, "HASH /folder/file.bin\r\n");
      snprintf(expected,
               sizeof(expected),
               "213 SHA-256 0-%lu %s /folder/file.bin\r\n",
               (unsigned long)(sizes[i] ? sizes[i] - 1 : 0),
               digest);
      assert(!strcmp(s.wire, expected));
      assert(s.opened == 1 && s.closed == 1 && !s.f.file);
      assert(s.f.result.file_read == sizes[i] && !s.f.result.transferring &&
             !s.f.result.transfers && !s.f.hash.active);
      // Every full chunk is followed by a tick that leaves storage free.
      assert(s.hash_idle_ticks >= sizes[i] / FTP_CHUNK);
      hash_run(&s, "xsha256 folder/file.bin\r\n");
      snprintf(expected, sizeof(expected), "250 %s\r\n", digest);
      assert(!strcmp(s.wire, expected) && s.opened == 2 && s.closed == 2);
    }
  }
  // Discovery and the single-algorithm option.
  init(&s);
  line(&s, "FEAT\r\n");
  assert(strstr(s.wire, "\r\n HASH SHA-256*;\r\n") &&
         strstr(s.wire, "\r\n XSHA256\r\n"));
  s.n = 0;
  line(&s, "OPTS HASH\r\nOPTS hash sha-256\r\nOPTS HASH MD5\r\n");
  assert(!strcmp(s.wire,
                 "200 SHA-256\r\n200 SHA-256\r\n501 Unknown algorithm, "
                 "current selection not changed\r\n"));
  s.n = 0;
  s.wire[0] = 0;
  line(&s, "HASH\r\n");
  line(&s, "HASH ../outside\r\n");
  assert(!strncmp(s.wire, "550 ", 4) && strstr(s.wire + 4, "\r\n550 ") &&
         !s.jobs_started && !s.f.hash.active);
  // A login is required; no storage job starts without one.
  Fake anonymous;
  memset(&anonymous, 0, sizeof(anonymous));
  anonymous.c = s.c;
  FtpIo io = s.f.io;
  io.ctx = io.fs_ctx = &anonymous;
  ftp_init(&anonymous.f, &anonymous.c, &io);
  assert(ftp_accept(&anonymous.f, 0));
  ticks(&anonymous, 1);
  anonymous.n = 0;
  line(&anonymous, "HASH /file\r\n");
  assert(!strncmp(anonymous.wire, "530 ", 4) && !anonymous.jobs_started);
  // Directories and missing files are refused before anything is opened;
  // open and read failures report an error and release the handle.
  init(&s);
  s.directory = true;
  hash_run(&s, "HASH /folder\r\n");
  assert(!strcmp(s.wire, "550 Not a file\r\n") && !s.opened &&
         !s.f.hash.active);
  s.directory = false;
  s.fail = FTP_STAT;
  s.fail_result = FTP_UPLOAD_MISSING;
  hash_run(&s, "XSHA256 /missing\r\n");
  assert(!strncmp(s.wire, "550 ", 4) && !s.opened && !s.f.hash.active &&
         !s.f.result.io_errors);
  init(&s);
  s.fail = FTP_OPEN;
  s.fail_result = FTP_FS_BUSY;
  hash_run(&s, "HASH /locked\r\n");
  assert(!strncmp(s.wire, "450 ", 4) && !s.opened && !s.f.file &&
         !s.f.hash.active);
  // A leading digit is still not a command name.
  hash_run(&s, "256SHA /file\r\n");
  assert(!strcmp(s.wire, "500 Invalid command\r\n"));
  init(&s);
  s.size = 3 * FTP_CHUNK;
  s.fail = FTP_READ;
  hash_run(&s, "XSHA256 /file\r\n");
  assert(!strncmp(s.wire, "451 ", 4) && s.opened == 1 && s.closed == 1 &&
         !s.f.hash.active && s.f.result.io_errors == 1);
  s.fail = FTP_CLOSE;
  hash_run(&s, "XSHA256 /file\r\n");
  assert(!strncmp(s.wire, "451 ", 4) && !strstr(s.wire, "250 "));
  // Other commands wait; ABOR and control loss close the file, and the next
  // digest starts from a clean state.
  init(&s);
  s.patterned_read = true;
  s.size = 4 * FTP_CHUNK;
  line(&s, "HASH /file\r\n");
  while (s.f.hash_bytes < 2 * FTP_CHUNK) {
    ticks(&s, 1);
  }
  s.n = 0;
  s.wire[0] = 0;
  line(&s, "SIZE /file\r\n");
  assert(!strcmp(s.wire, "450 Operation in progress\r\n"));
  s.n = 0;
  s.wire[0] = 0;
  line(&s, "ABOR\r\n");
  ticks(&s, 20);
  assert(!strcmp(s.wire, "426 Transfer aborted\r\n226 Abort complete\r\n") &&
         s.opened == s.closed && s.f.state == FTP_IDLE && !s.f.hash.active &&
         !s.f.hash_bytes);
  pattern_digest(s.size, digest);
  hash_run(&s, "XSHA256 /file\r\n");
  snprintf(expected, sizeof(expected), "250 %s\r\n", digest);
  assert(!strcmp(s.wire, expected));
  line(&s, "HASH /file\r\n");
  while (s.f.hash_bytes < FTP_CHUNK) {
    ticks(&s, 1);
  }
  ftp_control_lost(&s.f);
  ticks(&s, 20);
  assert(s.opened == s.closed && ftp_session_done(&s.f) && !s.f.hash.active);
  // Slow storage is not client inactivity: neither long reads nor a busy
  // shared owner end the session, and QUIT waits for the reply.
  init(&s);
  s.patterned_read = true;
  s.size = 6 * FTP_CHUNK;
  line(&s, "HASH /file\r\n");
  line(&s, "QUIT\r\n");
  s.shared_storage_busy = true;
  for (unsigned i = 0; i < 4; ++i) {
    ftp_tick(&s.f, s.f.now + 200000);
  }
  s.shared_storage_busy = false;
  for (unsigned bound = 0; !ftp_session_done(&s.f); ++bound) {
    assert(bound < 400);
    ftp_tick(&s.f, s.f.now + 100000);
  }
  pattern_digest(s.size, digest);
  snprintf(expected,
           sizeof(expected),
           "213 SHA-256 0-%lu %s /file\r\n221 Goodbye\r\n",
           (unsigned long)(s.size - 1),
           digest);
  assert(strstr(s.wire, expected) && !strstr(s.wire, "421") &&
         s.opened == s.closed);
}

int main(int argc, char **argv) {
  hash_tests();
  metadata_relock_tests();
  permission_fact_tests();
  if (argc == 2 && !strcmp(argv[1], "--parse-public-fixture")) {
    uint8_t data[513];
    size_t n = fread(data, 1, sizeof(data), stdin);
    FtpConfig c;
    putchar(ftp_config(data, n, &c) ? 0 : 1);
    return 0;
  }
  assert(argc == 1);
  command_gate_order_tests();
  command_token_consumption_tests();
  ascii_downloads();
  listing_tests();
  error_reply_tests();
  metadata_abort_tests();
  management_abort_boundary_tests();
  abort_close_failure_test();
  timestamp_abort_tests();
  download_restart_tests();
  acknowledgement_and_close_pressure_tests();
  paths();
  config();
  management_tests();
  long_storage_waits();
  pipelined_read();
  long_progressing_transfer();
  event_tests();
  control_compatibility();
  orderly_quit();
  Fake s;
  init(&s);
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  ticks(&s, 30);
  assert(s.f.transfer_queued == 17 && s.f.transfer_acked == 0 &&
         s.closed == 1 && !strstr(s.wire, "226"));
  ftp_acked(&s.f, 16);
  ticks(&s, 3);
  assert(!strstr(s.wire, "226"));
  ftp_acked(&s.f, 1);
  ticks(&s, 3);
  assert(strstr(s.wire, "226") && s.f.result.transfers == 1);
  assert(!strstr(s.wire, "private-password"));
  for (int fail = FTP_STAT; fail <= FTP_CLOSE; ++fail) {
    init(&s);
    s.fail = fail;
    ftp_connected(&s.f);
    line(&s, "RETR /file\r\n");
    ticks(&s, 40);
    assert(!strstr(s.wire, "226 Transfer complete") && !s.f.file &&
           !s.f.storage_pending && s.f.result.fs_errors == 1);
  }
  init(&s);
  s.short_read = true;
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  ticks(&s, 40);
  assert(strstr(s.wire, "451") && s.closed == 1 && s.f.result.transfers == 0);
  // Abort while open is actually in flight: completion must be drained/closed,
  // without publishing a successful download or reusing its data connection.
  init(&s);
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  while (s.op != FTP_OPEN) {
    ticks(&s, 1);
  }
  line(&s, "ABOR\r\n");
  ticks(&s, 40);
  assert(s.opened == s.closed && !s.f.file && !s.f.connected &&
         !s.f.passive_port);
  assert(strstr(s.wire, "426") && strstr(s.wire, "226 Abort complete"));
  init(&s);
  ftp_connected(&s.f);
  line(&s, "RETR /file\r\n");
  while (s.op != FTP_OPEN) {
    ticks(&s, 1);
  }
  ftp_control_lost(&s.f);
  ticks(&s, 40);
  assert(s.opened == s.closed && !s.f.result.session);
  init(&s);
  ftp_tick(&s.f, s.f.now + 15000);
  assert(!s.f.passive_port);
  init(&s);
  line(&s, "RETR /file\r\n");
  ftp_tick(&s.f, s.f.now + 15000);
  ticks(&s, 30);
  assert(strstr(s.wire, "425"));
  init(&s);
  s.block = true;
  assert(ftp_feed(&s.f, (void *)"NOOP\r\nNOOP\r\n", 12) == 6);
  assert(ftp_feed(&s.f, (void *)"NOOP\r\n", 6) == 0);
  s.block = false;
  ticks(&s, 2);
  uint32_t rng = 42;
  for (unsigned i = 0; i < 10000; ++i) {
    init(&s);
    uint8_t bytes[520];
    size_t n = i % sizeof(bytes);
    for (size_t k = 0; k < n; ++k) {
      rng = rng * 1664525 + 1013904223;
      bytes[k] = (uint8_t)(rng >> 24);
    }
    (void)ftp_feed(&s.f, bytes, n);
    ftp_stop(&s.f);
    ticks(&s, 20);
    assert(s.f.result.stopped);
  }
  puts(
      "FTP core: ACK-gated completion, async cancellation/errors, confinement, "
      "session config, timeouts, backpressure and 10000 fuzz inputs passed");
}
