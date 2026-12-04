// Actual native handle layer, with a host-only fake FatFs backend.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../source/arm9/filesystem.c"
#pragma GCC diagnostic ignored "-Wunused-parameter"
static unsigned closes;
static unsigned dircloses;
static bool manage_test;
static bool fail_after;
static bool fail_unlink;
static bool fail_close;
static unsigned names[3], rename_calls, fail_rename;
static unsigned named(const char *p) {
  return !strcmp(p, "temporary") ? 0 : !strcmp(p, "destination") ? 1 : 2;
}

FRESULT f_open(FIL *f, const TCHAR *p, BYTE m) {
  f->obj.objsize = 17;
  return FR_OK;
}

FRESULT f_close(FIL *f) {
  ++closes;
  return fail_close ? FR_DISK_ERR : FR_OK;
}

FRESULT f_opendir(DIR *d, const TCHAR *p) {
  return FR_OK;
}

FRESULT f_closedir(DIR *d) {
  ++dircloses;
  return FR_OK;
}

FRESULT f_read(FIL *f, void *b, UINT n, UINT *out) {
  *out = n;
  memset(b, 0, n);
  return FR_OK;
}

FRESULT f_write(FIL *f, const void *b, UINT n, UINT *out) {
  return FR_DENIED;
}

FRESULT f_sync(FIL *f) {
  return FR_OK;
}

FRESULT f_lseek(FIL *f, FSIZE_t n) {
  return FR_OK;
}

FRESULT f_readdir(DIR *d, FILINFO *i) {
  i->fname[0] = 0;
  return FR_OK;
}

FRESULT f_mount(FATFS *f, const TCHAR *p, BYTE o) {
  return FR_OK;
}

FRESULT f_getfree_step(FATFS *fs) {
  (void)fs;
  return FR_OK;
}
FRESULT f_getfree(const TCHAR *p, DWORD *n, FATFS **f) {
  return FR_DENIED;
}

FRESULT f_stat(const TCHAR *p, FILINFO *i) {
  memset(i, 0, sizeof(*i));
  return manage_test && names[named(p)] ? FR_OK : FR_NO_FILE;
}

FRESULT f_truncate(FIL *fp) {
  (void)fp;
  return FR_DENIED;
}

FRESULT f_utime(const TCHAR *p, const FILINFO *i) {
  return FR_DENIED;
}

FRESULT f_chdir(const TCHAR *p) {
  return FR_DENIED;
}

FRESULT f_mkdir(const TCHAR *p) {
  return FR_DENIED;
}

FRESULT f_rename(const TCHAR *p, const TCHAR *q) {
  if (!manage_test) {
    return FR_DENIED;
  }
  bool fail = ++rename_calls == fail_rename;
  if (fail && !fail_after) {
    return FR_DISK_ERR;
  }
  unsigned a = named(p), b = named(q);
  assert(names[a] && !names[b]);
  names[b] = names[a];
  names[a] = 0;
  return fail ? FR_DISK_ERR : FR_OK;
}

FRESULT f_unlink(const TCHAR *p) {
  if (!manage_test || fail_unlink) {
    return FR_DENIED;
  }
  names[named(p)] = 0;
  return FR_OK;
}

int main(void) {
  FHandle f[32];
  DHandle d[32];
  uint32_t n;
  char b[17];
  for (unsigned i = 0; i < 32; ++i) {
    assert(!fOpen(&f[i], "fixture", FA_READ));
    assert(f[i] == i);
    assert(!fOpenDir(&d[i], "fixture"));
  }
  FHandle sources[32];
  for (unsigned i = 0; i < 32; ++i) {
    assert(!fOpen(&sources[i], "prefix", FA_READ));
  }
  FHandle log, extra;
  assert(!fOpen(&log, "event-log", FA_WRITE) && log == 64);
  assert(fOpen(&extra, "fixture", FA_READ) == RES_FR_TOO_MANY_OPEN_FILES);
  assert(fOpenDir(&extra, "fixture") == RES_FR_TOO_MANY_OPEN_FILES);
  for (unsigned i = 0; i < 31; ++i) {
    assert(!fClose(f[i]));
    assert(!fCloseDir(d[i]));
  }
  assert(!fRead(f[31], b, sizeof(b), &n) && n == 17);
  assert(fSize(f[31]) == 17);
  FILINFO info;
  assert(!fReadDir(d[31], &info, 1, &n));
  assert(n == 0);
  assert(fClose(f[0]) == RES_FR_INVALID_OBJECT);
  assert(fCloseDir(d[0]) == RES_FR_INVALID_OBJECT);
  assert(fClose(65) == RES_FR_INVALID_OBJECT);
  assert(fCloseDir(UINT32_MAX) == RES_FR_INVALID_OBJECT);
  assert(!fOpen(&extra, "reuse", FA_READ) && extra == 0);
  assert(!fClose(extra));
  fsDeinit();
  assert(closes == 66 && dircloses == 32);
  assert(!filesystem_state.file_count && !filesystem_state.directory_count &&
         !filesystem_state.file_bitmap[0] && !filesystem_state.file_bitmap[1] &&
         !filesystem_state.directory_bitmap);
  // A failed close cannot release a slot still locked by FatFs.
  assert(!fOpen(&extra, "failed-close", FA_READ));
  fail_close = true;
  assert(fClose(extra) == RES_FR_DISK_ERR && file_handle_valid(extra));
  fail_close = false;
  assert(!fClose(extra));
  manage_test = true;
  for (unsigned phase = 1; phase <= 2; ++phase) {
    for (unsigned after = 0; after < 2; ++after) {
      names[0] = 2;
      names[1] = 1;
      names[2] = 0;
      rename_calls = 0;
      fail_rename = phase;
      fail_after = after;
      assert(fReplace("temporary", "destination", "backup") == RES_FR_DISK_ERR);
      assert(names[1] == 1 ||
             names[2] == 1);  // Original survives every ambiguous error.
      assert(names[0] == 2 ||
             names[1] == 2);  // Staged data is never deleted on failure.
    }
  }
  names[0] = 2;
  names[1] = 1;
  names[2] = 0;
  rename_calls = 0;
  fail_rename = 0;
  fail_unlink = true;
  assert(fReplace("temporary", "destination", "backup") == RES_FR_DENIED);
  assert(names[1] == 2 && names[2] == 1);
  fail_unlink = false;
  puts("native handle holes/reuse/capacity/shutdown PASS");
  return 0;
}
