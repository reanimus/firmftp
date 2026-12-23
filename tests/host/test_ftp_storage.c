// Actual native reload path with host-only SD/PXI/cache shims.
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "../../source/arm11/ftp_storage.c"

// Supply the native linker range without mapping device addresses. The
// sentinel stands for persistent allocator metadata owned by other layers.
extern uint8_t test_work[4096];
#ifdef __APPLE__
__asm__(
    ".data\n.p2align 5\n.globl _test_work\n_test_work:\n"
    ".globl ___ftp_work_start\n___ftp_work_start:\n.space 4096\n"
    ".globl ___ftp_work_end\n___ftp_work_end:\n.text\n");
#else
__asm__(
    ".data\n.p2align 5\n.globl test_work\ntest_work:\n"
    ".globl __ftp_work_start\n__ftp_work_start:\n.space 4096\n"
    ".globl __ftp_work_end\n__ftp_work_end:\n.text\n");
#endif
static unsigned arena_cleans;
static unsigned root_stats;
static bool ipc_pending;
static u32 next_result;
static u32 last_cmd, last_args[6], last_n;
static unsigned dir_reads;
static unsigned dir_closes;
static Result root_close_error, stat_error;
static char stat_leaf[FTP_ROOT_MAX];
void cleanDCacheRange(const void *p, size_t n) {
  if (p == test_work) {
    assert(n == sizeof(test_work));
    ++arena_cleans;
  }
}

Result fStat(const char *p, FILINFO *out) {
  assert(!strncmp(p, "sdmc:/", 6));
  ++root_stats;
  if (stat_error) {
    return stat_error;
  }
  memset(out, 0, sizeof(*out));
  const char *leaf = strrchr(p, '/') + 1;
  if (!strcmp(leaf, "Missing")) {
    return 1;
  }
  out->fattrib = !strcmp(leaf, "File") ? 0 : AM_DIR;
  strcpy(out->fname, leaf);
  strcpy(stat_leaf, leaf);
  return 0;
}

Result fOpenDir(DHandle *h, const char *p) {
  assert(!strncmp(p, "sdmc:/", 6));
  *h = 1;
  dir_reads = 0;
  return 0;
}

Result fReadDir(DHandle h, FILINFO *i, u32 n, u32 *count) {
  assert(h == 1 && n == 1);
  *count = dir_reads++ == 0;
  strcpy(i->fname,
         !strcmp(stat_leaf, "SHARED~1")  ? "Shared files"
         : !strcmp(stat_leaf, "FIRMF~1") ? "firmftp"
                                         : stat_leaf);
  i->fattrib = AM_DIR;
  return 0;
}

Result fCloseDir(DHandle h) {
  assert(h == 1);
  ++dir_closes;
  return root_close_error;
}

bool PXI_beginCmd(u32 cmd, const u32 *args, u32 n) {
  assert(n <= 6);
  last_cmd = cmd;
  last_n = n;
  memcpy(last_args, args, n * sizeof(*args));
  assert(n && !ipc_pending);
  ipc_pending = true;
  return true;
}

bool PXI_pollCmd(u32 *result) {
  assert(ipc_pending);
  ipc_pending = false;
  *result = next_result;
  next_result = 0;
  return true;
}

void platform_fault(const char *s) {
  (void)s;
  abort();
}

void wifi_secret_clear(void *p, size_t n) {
  memset(p, 0, n);
}

static bool canceled(void) {
  return true;
}

int main(void) {
  FtpConfig c = {.root = "sd:/ftp/",
                 .user = "test",
                 .password = "test-only",
                 .sessions = 2,
                 .writes = true,
                 .unlocked = true};
  memset(test_work, 0xa5, sizeof(test_work));
  assert(ftp_native_load(&c, NULL));
  assert(arena_cleans == 1);
  for (size_t i = 0; i < sizeof(test_work); ++i) {
    assert(!test_work[i]);
  }
  assert(!ftp_native_config()->unlocked);
  SettingsLogin login = {.fields = SETTINGS_PASSWORD,
                         .password = "new-password"};
  FtpConfig preserved = *ftp_native_config();
  assert(ftp_native_set_login(&login));
  strcpy(preserved.password, "new-password");
  assert(!memcmp(&preserved, ftp_native_config(), sizeof(preserved)));
  login.fields = SETTINGS_USERNAME;
  settings_erase(login.password, sizeof(login.password));
  strcpy(login.username, "new-user");
  assert(ftp_native_set_login(&login));
  strcpy(preserved.user, "new-user");
  assert(!memcmp(&preserved, ftp_native_config(), sizeof(preserved)));
  login.username[0] = ':';
  assert(!ftp_native_set_login(&login));
  assert(!memcmp(&preserved, ftp_native_config(), sizeof(preserved)));
  assert(ftp_upload_native_unlock());
  // A drained restart must not destroy another layer's initialized memory.
  memset(test_work, 0x5a, sizeof(test_work));
  for (unsigned attempt = 0; attempt < 3; ++attempt) {
    assert(ftp_native_load(&c, NULL));
    assert(!ftp_native_config()->unlocked);
    assert(arena_cleans == 1);
    for (size_t i = 0; i < sizeof(test_work); ++i) {
      assert(test_work[i] == 0x5a);
    }
  }
  assert(!ftp_native_load(&c, canceled));
  assert(ftp_native_load(&c, NULL));
  assert(arena_cleans == 1);
  // Native paths always start at SD, even with a stale caller configuration.
  strcpy(c.root, "sd:/Shared files/Nested/");
  root_stats = 0;
  assert(ftp_native_load(&c, NULL) && root_stats == 1);
  assert(!strcmp(ftp_native_config()->root, "sd:/"));
  assert(ftp_upload_native_unlock());
  const FtpIo *io = ftp_native_storage(0);
  Storage *s = io->fs_ctx;
  FtpFsResult result;
  for (unsigned op = FTP_STAT; op <= FTP_DIRCLOSE; ++op) {
    assert(io->begin(s, (FtpOp)op, "/dir/file.bin"));
    assert(!strcmp(s->path, "sdmc:/dir/file.bin"));
    assert(io->poll(s, &result) && !result.error);
  }
  assert(io->begin(s, FTP_STAT, "/"));
  assert(!strcmp(s->path, "sdmc:/"));
  assert(io->poll(s, &result));
  assert(io->seek(s, 1025));
  assert(last_cmd == IPC_CMD9_FLSEEK && last_args[1] == 1025 && last_n == 2);
  assert(io->poll(s, &result));
  assert(io->begin(s, FTP_SOURCE_OPEN, "/café.bin"));
  s->handle = 42;
  assert(io->poll(s, &result) && s->source == 42);
  assert(io->begin(s, FTP_SOURCE_READ, "/café.bin"));
  assert(last_args[4] == 42);
  s->count = 3;
  memcpy(s->data, "old", 3);
  assert(io->poll(s, &result) && result.bytes == 3 &&
         !memcmp(result.data, "old", 3));
  assert(io->begin(s, FTP_SOURCE_CLOSE, "/café.bin"));
  assert(last_args[0] == 42);
  assert(io->poll(s, &result));
  assert(io->begin(s, FTP_STAT, "/file.bin"));
  s->info.fattrib = AM_RDO;
  s->info.fdate = (46 << 9) | (10 << 5) | 10;
  s->info.ftime = (14 << 11) | (23 << 5) | 15;
  assert(io->poll(s, &result) && result.has_time && result.read_only &&
         result.has_clock && result.observed_at == 1792072800);
  int64_t utc;
  assert(ftp_calendar(2026, 10, 10, 14, 23, 30, &utc) &&
         utc == result.modified);
  const u32 native_errors[] = {RES_FR_NO_FILE,
                               RES_FR_NO_PATH,
                               RES_FR_DENIED,
                               RES_FR_WRITE_PROTECTED,
                               RES_FR_LOCKED,
                               RES_FR_NOT_ENOUGH_CORE,
                               RES_FR_DISK_ERR};
  const int mapped[] = {FTP_UPLOAD_MISSING,
                        FTP_UPLOAD_MISSING,
                        FTP_FS_DENIED,
                        FTP_FS_DENIED,
                        FTP_FS_BUSY,
                        RES_FR_NOT_ENOUGH_CORE,
                        RES_FR_DISK_ERR};
  for (unsigned i = 0; i < sizeof(mapped) / sizeof(*mapped); ++i) {
    assert(io->begin(s, FTP_STAT, "/file"));
    next_result = native_errors[i];
    assert(io->poll(s, &result) && result.error == mapped[i]);
  }
  // A command accepted before relock keeps native write/publication/cleanup
  // authority. Neither another slot nor later commands inherit that grant.
  io->write_authorization(s, true);
  ftp_native_set_policy(false, true);
  assert(ftp_native_config()->unlocked && !s->direct_upload);
  ftp_native_set_policy(true, true);
  assert(!ftp_native_config()->unlocked && s->write_authorized);
  assert(!storage[1].write_authorized);
  const FtpOp ops[] = {
      FTP_UPLOAD_CREATE, FTP_UPLOAD_WRITE, FTP_UPLOAD_PUBLISH, FTP_UPLOAD_DROP};
  for (unsigned i = 0; i < 4; ++i) {
    assert(io->upload(s,
                      ops[i],
                      "/dir/file.bin",
                      "/dir/F0000001.TMP",
                      (const uint8_t *)"abc",
                      3));
    assert(!strcmp(s->path, "sdmc:/dir/file.bin"));
    assert(!strcmp(s->temporary, "sdmc:/dir/F0000001.TMP"));
    if (ops[i] == FTP_UPLOAD_PUBLISH) {
      assert(last_cmd == IPC_CMD9_FREPLACE && last_n == 6);
      assert(!strcmp(s->backup, "sdmc:/dir/B0000001.TMP"));
    }
    assert(io->poll(s, &result) && !result.error);
  }
  const FtpOp mutations[] = {FTP_MKDIR, FTP_DELETE, FTP_RMDIR, FTP_RENAME};
  for (unsigned i = 0; i < 4; ++i) {
    assert(io->manage(s, mutations[i], "/from", "/to"));
    assert(!strcmp(s->path, "sdmc:/from"));
    assert(!strcmp(s->temporary, "sdmc:/to"));
    assert(last_cmd == (i == 0   ? IPC_CMD9_FMKDIR
                        : i == 3 ? IPC_CMD9_FRENAME
                                 : IPC_CMD9_FREMOVE));
    if (i == 1 || i == 2) {
      assert(last_n == 3 && last_args[2] == (i == 2));
    }
    assert(!io->manage(s, mutations[i], "/other", "/next"));
    assert(!strcmp(s->path, "sdmc:/from"));
    assert(io->poll(s, &result) && !result.error);
  }
  io->write_authorization(s, false);
  assert(!s->write_authorized && !ftp_native_config()->unlocked);
  assert(ftp_upload_native_unlock());
  stat_error = RES_FR_DISK_ERR;
  assert(!ftp_native_load(&c, NULL));
  stat_error = 0;
  c.always_writable = true;
  assert(ftp_native_load(&c, NULL) && ftp_native_config()->unlocked);
  ftp_native_lock_writes();
  assert(ftp_native_config()->unlocked);
  assert(ftp_native_load(&c, NULL) && ftp_native_config()->unlocked);
  c.always_writable = false;
  assert(ftp_native_load(&c, NULL) && !ftp_native_config()->unlocked);
  assert(ftp_upload_native_unlock());
  assert(io->begin(s, FTP_STAT, "/"));
  assert(!strcmp(s->path, "sdmc:/"));
  assert(io->poll(s, &result));
  assert(io->begin(s, FTP_OPEN, "/3ds/firmftp/firmftp.ini"));
  assert(!strcmp(s->path, "sdmc:/3ds/firmftp/firmftp.ini"));
  assert(io->poll(s, &result));
  assert(io->upload(s,
                    FTP_UPLOAD_CREATE,
                    "/file.bin",
                    "/F0000002.TMP",
                    (const uint8_t *)"abc",
                    3));
  assert(!strcmp(s->path, "sdmc:/file.bin") &&
         !strcmp(s->temporary, "sdmc:/F0000002.TMP"));
  assert(io->poll(s, &result));
  // Metadata and direct-upload commands retain buffers/ownership until poll.
  assert(io->set_time(s, "/file.bin", 0x585dbf7d));
  assert(last_cmd == IPC_CMD9_FUTIME && last_n == 3 &&
         last_args[2] == 0x585dbf7d);
  assert(!io->set_time(s, "/other.bin", 0x585dbf7d) &&
         !strcmp(s->path, "sdmc:/file.bin"));
  next_result = RES_FR_LOCKED;
  assert(io->poll(s, &result) && result.error == FTP_FS_BUSY);
  c.direct_uploads = true;
  assert(ftp_native_load(&c, NULL) && !ftp_native_config()->unlocked);
  assert(ftp_upload_native_unlock());
  io->write_authorization(s, true);
  ftp_native_set_policy(false, false);
  ftp_native_set_policy(true, false);
  assert(!ftp_native_config()->unlocked && s->direct_upload);
  assert(io->open_upload(s, "/file.bin", 1025));
  assert(last_cmd == IPC_CMD9_FUPLOAD_OPEN && last_n == 5 &&
         last_args[4] == 1025);
  assert(!io->open_upload(s, "/other.bin", 0) &&
         !strcmp(s->path, "sdmc:/file.bin"));
  s->handle = 51;
  assert(io->poll(s, &result) && !result.error && s->file == 51);
  assert(io->upload(
      s, FTP_UPLOAD_WRITE, "/file.bin", "", (const uint8_t *)"abc", 3));
  assert(last_cmd == IPC_CMD9_FWRITE && last_args[4] == 51);
  s->count = 3;
  assert(io->poll(s, &result) && result.bytes == 3);
  assert(io->begin(s, FTP_UPLOAD_TRUNCATE, "/file.bin"));
  assert(last_cmd == IPC_CMD9_FTRUNCATE && last_n == 1 && last_args[0] == 51);
  assert(io->poll(s, &result));
  assert(io->open_upload(s, "/file.bin", 4096));
  next_result = RES_FR_INVALID_PARAMETER;
  assert(io->poll(s, &result) && result.error == FTP_UPLOAD_RANGE);
  io->write_authorization(s, false);
  assert(ftp_upload_native_unlock());
  ftp_native_set_policy(true, false);
  assert(
      ftp_native_config()->unlocked);  // Unchanged protection preserves unlock.
  ftp_native_set_policy(false, true);
  ftp_native_lock_writes();
  assert(ftp_native_config()
             ->unlocked);  // Recovery policy when protection is off.
  ftp_native_set_policy(true, true);
  assert(!ftp_native_config()->unlocked);
  // Low-battery lock: refuses new mutations under either protection setting
  // and declines a local unlock, without revoking an accepted operation. It
  // survives policy saves and reloads. Release re-allows writes only when
  // protection is off; otherwise a fresh local unlock is required.
  assert(!ftp_native_battery_locked() && ftp_upload_native_unlock());
  io->write_authorization(s, true);
  ftp_native_battery_lock(true);
  assert(ftp_native_battery_locked() && !ftp_native_config()->unlocked &&
         s->write_authorized);
  assert(!ftp_upload_native_unlock() && !ftp_native_config()->unlocked);
  io->write_authorization(s, false);
  ftp_native_set_policy(false, true);
  assert(ftp_native_config()->always_writable &&
         !ftp_native_config()->unlocked);
  ftp_native_lock_writes();
  assert(!ftp_native_config()->unlocked);
  FtpConfig writable = c;
  writable.writes = writable.always_writable = true;
  assert(ftp_native_load(&writable, NULL) && !ftp_native_config()->unlocked &&
         ftp_native_battery_locked());
  ftp_native_battery_lock(false);
  assert(!ftp_native_battery_locked() && ftp_native_config()->unlocked);
  ftp_native_battery_lock(true);
  ftp_native_set_policy(true, true);
  ftp_native_battery_lock(false);
  assert(!ftp_native_config()->unlocked && ftp_upload_native_unlock());
  ftp_native_lock_writes();
  assert(ftp_native_load(&c, NULL) && !ftp_native_config()->unlocked);
  strcpy(c.root, "sd:/3ds/firmftp/");
  assert(ftp_native_load(&c, NULL));
  // A pending ARM9 request must be refused before any buffer is altered.
  owner = &storage[0];
  owner->op = FTP_UPLOAD_WRITE;
  owner->data[0] = 0x7b;
  assert(!ftp_native_load(&c, NULL));
  assert(owner == &storage[0]);
  assert(owner->op == FTP_UPLOAD_WRITE && owner->data[0] == 0x7b);
  owner = NULL;
  // A latched completion is still owned until the application collects it.
  assert(ftp_native_storage_safe());
  assert(io->begin(s, FTP_STAT, "/file.bin"));
  assert(!ftp_native_storage_safe());
  assert(ftp_native_storage_yield() && !ftp_native_storage_safe());
  assert(io->poll(s, &result) && ftp_native_storage_safe());
  assert(ftp_upload_native_unlock());
  // A prior write error is not an outstanding handle: successful close makes
  // teardown safe, independent of the core's historical io_errors counter.
  assert(io->upload(
      s, FTP_UPLOAD_WRITE, "/file.bin", "", (const uint8_t *)"abc", 3));
  next_result = RES_FR_DISK_ERR;
  assert(io->poll(s, &result) && result.error);
  assert(io->begin(s, FTP_CLOSE, "/file.bin"));
  assert(io->poll(s, &result) && !result.error && ftp_native_storage_safe());
  // A failed close may leave an ARM9 lock alive even after the core considers
  // its session stopped. Neither reload nor a later successful close clears
  // that uncertainty (a slot may meanwhile have been reused).
  const FtpOp closes[] = {FTP_CLOSE, FTP_SOURCE_CLOSE, FTP_DIRCLOSE};
  for (unsigned i = 0; i < sizeof(closes) / sizeof(*closes); ++i) {
    close_failed = false;  // Independent synthetic boot for each fixture.
    assert(io->begin(s, closes[i], "/file.bin"));
    next_result = RES_FR_DISK_ERR;
    assert(io->poll(s, &result) && result.error);
    assert(!ftp_native_storage_safe());
    unsigned before = root_stats;
    assert(!ftp_native_load(&c, NULL) && root_stats == before);
    assert(io->begin(s, closes[i], "/file.bin"));
    assert(io->poll(s, &result) && !result.error);
    assert(!ftp_native_storage_safe());
  }
  close_failed = false;
  puts(
      "native FTP reload: boot-only arena clear, persistent metadata, relock "
      "and in-flight ownership PASS");
}

void log_native_poll(void) {
} /* File sink disabled in this storage-only test. */

bool log_native_storage_busy(void) {
  return false;
}

bool clock_native_utc(int64_t *seconds) {
  *seconds = 1792072800;
  return true;
}
