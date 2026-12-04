// Exercise the pinned FatFs implementation on an in-memory FAT12 volume.
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "ff.h"
#define RES_OK DISK_RES_OK
#include "diskio.h"
#undef RES_OK
#include "../../source/arm9/filesystem.c"

static BYTE disk[100][512];
DWORD get_fattime(void) {
  return (46u << 25) | (10u << 21) | (10u << 16) | (14u << 11) | (23u << 5) |
         15u;
}

DSTATUS disk_initialize(BYTE p) {
  return p ? STA_NOINIT : 0;
}

DSTATUS disk_status(BYTE p) {
  return disk_initialize(p);
}

DRESULT disk_read(BYTE p, BYTE *b, LBA_t s, UINT n) {
  if (p || s >= 100 || n > 100 - s) {
    return RES_PARERR;
  }
  memcpy(b, disk[s], n * 512);
  return DISK_RES_OK;
}

DRESULT disk_write(BYTE p, const BYTE *b, LBA_t s, UINT n) {
  if (p || s >= 100 || n > 100 - s) {
    return RES_PARERR;
  }
  memcpy(disk[s], b, n * 512);
  return DISK_RES_OK;
}

DRESULT disk_ioctl(BYTE p, BYTE cmd, void *b) {
  (void)b;
  return !p && cmd == CTRL_SYNC ? DISK_RES_OK : RES_PARERR;
}

void *ff_memalloc(UINT n) {
  return malloc(n);
}

void ff_memfree(void *p) {
  free(p);
}

static void put(const char *path, const char *text) {
  FHandle h;
  u32 n;
  assert(!fOpen(&h, path, FA_WRITE | FA_CREATE_NEW));
  assert(!fWrite(h, text, strlen(text), &n) && n == strlen(text));
  assert(!fSync(h));
  assert(!fClose(h));
}

static void check(const char *path, const char *text) {
  FHandle h;
  u32 n;
  char buf[32] = {0};
  assert(!fOpen(&h, path, FA_READ));
  assert(!fRead(h, buf, sizeof(buf), &n) && n == strlen(text) &&
         !memcmp(buf, text, n));
  assert(!fClose(h));
}

int main(void) {
  BYTE *b = disk[0];
  b[0] = 0xeb;
  b[1] = 0x3c;
  b[2] = 0x90;
  memcpy(b + 3, "MSDOS5.0", 8);
  b[12] = 2;
  b[13] = 1;
  b[14] = 1;
  b[16] = 1;
  b[17] = 16;
  b[19] = 100;
  b[21] = 0xf8;
  b[22] = 1;
  b[510] = 0x55;
  b[511] = 0xaa;
  disk[1][0] = 0xf8;
  disk[1][1] = disk[1][2] = 0xff;
  // A CP437-only short name may expand to 34 UTF-8 bytes even with no LFN.
  memset(disk[2], 0xc9, 11);
  disk[2][11] = AM_ARC;
  assert(!fMount(FS_DRIVE_SDMC));
  // Space presentation uses cached allocation counts only. FAT12 has no
  // FSInfo: the one startup scan establishes the count, then mutations update
  // it.
  StorageSpace space;
  assert(!firmftp_filesystem_space(&space));
  assert(space.valid == STORAGE_SPACE_TOTAL_VALID && space.total_bytes);
  u64 free_bytes;
  assert(!fGetFree(FS_DRIVE_SDMC, &free_bytes));
  assert(!firmftp_filesystem_space(&space));
  assert(space.valid == (STORAGE_SPACE_TOTAL_VALID | STORAGE_SPACE_FREE_VALID));
  assert(space.free_bytes == free_bytes);
  put("sdmc:/space-test.bin", "one cluster");
  assert(!firmftp_filesystem_space(&space));
  assert(space.free_bytes < free_bytes);
  assert(!fRemove("sdmc:/space-test.bin", false));
  assert(!firmftp_filesystem_space(&space) && space.free_bytes == free_bytes);
  FILINFO short_info;
  const char *short_path = "sdmc:/╔╔╔╔╔╔╔╔.╔╔╔";
  assert(!fStat(short_path, &short_info) &&
         !strcmp(short_info.fname, short_path + 6));
  assert(!fRemove(short_path, false));
  put("sdmc:/café 日本語 😀.bin", "unicode");
  check("sdmc:/CAFÉ 日本語 😀.bin", "unicode");
  FILINFO stamp;
  assert(!fStat("sdmc:/café 日本語 😀.bin", &stamp));
  assert(((u32)stamp.fdate << 16 | stamp.ftime) == get_fattime());
  u32 modified =
      (44u << 25) | (2u << 21) | (29u << 16) | (23u << 11) | (59u << 5) | 29u;
  assert(!fUtime("sdmc:/café 日本語 😀.bin", modified));
  assert(!fStat("sdmc:/café 日本語 😀.bin", &stamp));
  assert(((u32)stamp.fdate << 16 | stamp.ftime) == modified);
  check("sdmc:/café 日本語 😀.bin", "unicode");
  assert(!fRemove("sdmc:/café 日本語 😀.bin", false));
  // Full FAT LFN capacity: 255 UTF-16 units / 765 UTF-8 bytes.
  assert(!fMkdir("sdmc:/long"));
  char longpath[1024] = "sdmc:/long/";
  for (unsigned i = 0; i < 255; ++i) {
    memcpy(longpath + 11 + i * 3, "日", 3);
  }
  longpath[776] = 0;
  put(longpath, "long unicode");
  check(longpath, "long unicode");
  DHandle names;
  u32 count;
  assert(!fOpenDir(&names, "sdmc:/long"));
  assert(!fReadDir(names, &stamp, 1, &count) && count == 1);
  assert(strlen(stamp.fname) == 765 && !strcmp(stamp.fname, longpath + 11));
  assert(!fCloseDir(names));
  assert(!fRemove(longpath, false));
  assert(!fRemove("sdmc:/long", true));
  assert(!fMkdir("sdmc:/Shared files"));
  assert(!fMkdir("sdmc:/Shared files/nested"));
  put("sdmc:/Shared files/nested/Long filename.bin", "old");
  FHandle reader, other;
  DHandle dir;
  assert(!fOpen(&reader, "sdmc:/SHARED~1/nested/LONGFI~1.BIN", FA_READ));
  assert(
      !fOpen(&other, "sdmc:/Shared files/nested/Long filename.bin", FA_READ));
  assert(!fClose(other));
  assert(fOpen(&other,
               "sdmc:/Shared files/nested/Long filename.bin",
               FA_WRITE) == RES_FR_LOCKED);
  assert(fRemove("sdmc:/Shared files/nested/Long filename.bin", false) ==
         RES_FR_LOCKED);
  assert(fUtime("sdmc:/Shared files/nested/Long filename.bin", modified) ==
         RES_FR_LOCKED);
  assert(fUtime("sdmc:/SHARED~1", modified) == RES_FR_LOCKED);
  assert(fRename("sdmc:/Shared files/nested/LONGFI~1.BIN", "sdmc:/moved.bin") ==
         RES_FR_LOCKED);
  assert(fRename("sdmc:/Shared files", "sdmc:/renamed") == RES_FR_LOCKED);
  assert(fRename("sdmc:/SHARED~1/nested", "sdmc:/renamed") == RES_FR_LOCKED);
  assert(!fClose(reader));
  assert(!fOpenDir(&dir, "sdmc:/SHARED~1/nested"));
  assert(fRename("sdmc:/Shared files", "sdmc:/renamed") == RES_FR_LOCKED);
  assert(!fCloseDir(dir));
  assert(fRename("sdmc:/Shared files", "sdmc:/SHARED~1/nested/loop") ==
         RES_FR_DENIED);
  assert(fRemove("sdmc:/Shared files", false) == RES_FR_DENIED);
  assert(fRemove("sdmc:/Shared files", true) == RES_FR_DENIED);
  assert(fRemove("sdmc:/Shared files/nested/Long filename.bin", true) ==
         RES_FR_DENIED);
  assert(!fRename("sdmc:/Shared files/nested/Long filename.bin",
                  "sdmc:/moved.bin"));
  assert(!fRename("sdmc:/Shared files", "sdmc:/renamed"));
  assert(!fRemove("sdmc:/renamed/nested", true));
  assert(!fRemove("sdmc:/renamed", true));
  put("sdmc:/F0000001.TMP", "replacement");
  put("sdmc:/B0000001.TMP", "foreign");
  assert(fReplace("sdmc:/F0000001.TMP",
                  "sdmc:/moved.bin",
                  "sdmc:/B0000001.TMP") == RES_FR_EXIST);
  check("sdmc:/moved.bin", "old");
  check("sdmc:/B0000001.TMP", "foreign");
  assert(!fUnlink("sdmc:/B0000001.TMP"));
  assert(!fOpen(&reader, "sdmc:/moved.bin", FA_READ));
  assert(fReplace("sdmc:/F0000001.TMP",
                  "sdmc:/moved.bin",
                  "sdmc:/B0000001.TMP") == RES_FR_LOCKED);
  assert(!fClose(reader));
  assert(
      !fReplace("sdmc:/F0000001.TMP", "sdmc:/moved.bin", "sdmc:/B0000001.TMP"));
  check("sdmc:/moved.bin", "replacement");
  FILINFO info;
  assert(fStat("sdmc:/B0000001.TMP", &info) == RES_FR_NO_FILE);
  // Deterministic failed second rename: nonexistent staged file. Restore old.
  assert(fReplace("sdmc:/missing.tmp",
                  "sdmc:/moved.bin",
                  "sdmc:/B0000002.TMP") == RES_FR_NO_FILE);
  check("sdmc:/moved.bin", "replacement");
  assert(fStat("sdmc:/B0000002.TMP", &info) == RES_FR_NO_FILE);
  put("sdmc:/F0000003.TMP", "");
  assert(
      !fReplace("sdmc:/F0000003.TMP", "sdmc:/empty.bin", "sdmc:/B0000003.TMP"));
  check("sdmc:/empty.bin", "");
  assert(fRename("sdmc:/moved.bin", "sdmc:/empty.bin") == RES_FR_EXIST);
  check("sdmc:/moved.bin", "replacement");
  assert(!fRemove("sdmc:/moved.bin", false));
  assert(!fRemove("sdmc:/empty.bin", false));
  // In-place writer locking survives aliases; close/remount preserves prefix.
  put("sdmc:/resume.bin", "abcdef");
  FHandle upload_handle;
  assert(!fOpenUpload(&upload_handle, "sdmc:/resume.bin", 3));
  assert(fOpen(&reader, "sdmc:/RESUME.BIN", FA_READ) == RES_FR_LOCKED);
  assert(fOpenUpload(&other, "sdmc:/RESUME.BIN", 0) == RES_FR_LOCKED);
  u32 wrote;
  assert(!fWrite(upload_handle, "XYZ", 3, &wrote) && wrote == 3);
  assert(!fClose(upload_handle));
  assert(!fUnmount(FS_DRIVE_SDMC));
  assert(!fMount(FS_DRIVE_SDMC));
  check("sdmc:/resume.bin", "abcXYZ");
  assert(fOpenUpload(&upload_handle, "sdmc:/resume.bin", 7) ==
         RES_FR_INVALID_PARAMETER);
  check("sdmc:/resume.bin", "abcXYZ");
  assert(!fOpenUpload(&upload_handle, "sdmc:/resume.bin", 3));
  assert(!fWrite(upload_handle, "!", 1, &wrote) && wrote == 1);
  assert(!fTruncate(upload_handle));
  assert(!fSync(upload_handle));
  assert(!fClose(upload_handle));
  check("sdmc:/resume.bin", "abc!");
  assert(!fRemove("sdmc:/resume.bin", false));
  assert(!filesystem_state.file_count && !filesystem_state.directory_count);
  fsDeinit();
  puts(
      "native FatFs management: typed deletes, aliases, reader/writer locks, "
      "ancestor locks, self-move rejection, replacement/rollback and backup "
      "collisions PASS");
}
