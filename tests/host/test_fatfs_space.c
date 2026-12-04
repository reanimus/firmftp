/* SPDX-License-Identifier: GPL-3.0-only */
// Real FatFs on a disposable RAM disk. Including the implementation also lets
// us exercise its allocation primitive at both sides of the scan cursor.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../libraries/libn3ds/libraries/fatfs/source/ff.c"

#define SECTORS 70000u
static BYTE *image;
static unsigned reads, writes;
static bool fail_read, fail_write;
DSTATUS disk_initialize(BYTE drive) {
  return drive ? STA_NOINIT : 0;
}
DSTATUS disk_status(BYTE drive) {
  return disk_initialize(drive);
}
DRESULT disk_read(BYTE drive, BYTE *out, LBA_t sector, UINT count) {
  assert(!drive && count && sector < SECTORS && count <= SECTORS - sector);
  reads += count;
  if (fail_read) {
    return RES_ERROR;
  }
  memcpy(out, image + sector * 512, count * 512);
  return RES_OK;
}
DRESULT disk_write(BYTE drive, const BYTE *in, LBA_t sector, UINT count) {
  assert(!drive && count && sector < SECTORS && count <= SECTORS - sector);
  writes += count;
  if (fail_write) {
    return RES_ERROR;
  }
  memcpy(image + sector * 512, in, count * 512);
  return RES_OK;
}
DRESULT disk_ioctl(BYTE drive, BYTE cmd, void *out) {
  (void)out;
  return !drive && cmd == CTRL_SYNC ? RES_OK : RES_PARERR;
}
DWORD get_fattime(void) {
  return (46u << 25) | (12u << 21) | (1u << 16);
}
void *ff_memalloc(UINT size) {
  return malloc(size);
}
void ff_memfree(void *buffer) {
  free(buffer);
}

static void mount_disk(FATFS *fs, bool fat32, bool cached) {
  memset(image, 0, SECTORS * 512u);
  BYTE *boot = image;
  boot[0] = 0xeb;
  boot[2] = 0x90;
  memcpy(boot + 3, "MSDOS5.0", 8);
  st_16(boot + 11, 512);
  boot[13] = fat32 ? 1 : 2;
  st_16(boot + 14, 32);
  boot[16] = 2;
  boot[21] = 0xf8;
  st_32(boot + 32, SECTORS);
  if (fat32) {
    st_32(boot + 36, 600);
    st_32(boot + 44, 2);
    st_16(boot + 48, 1);
    memcpy(boot + 82, "FAT32   ", 8);
    BYTE *info = image + 512;
    st_32(info, 0x41615252);
    st_32(info + 484, 0x61417272);
    st_32(info + 488, cached ? SECTORS - 1232 - 1 : 0xffffffff);
    st_32(info + 492, 0xffffffff);
    st_16(info + 510, 0xaa55);
    st_32(image + 32 * 512, 0xffffff8);
    st_32(image + 32 * 512 + 4, 0xfffffff);
    st_32(image + 32 * 512 + 8, 0xfffffff);
  } else {
    st_16(boot + 17, 512);
    st_16(boot + 22, 300);
    st_16(image + 32 * 512, 0xfff8);
    st_16(image + 32 * 512 + 2, 0xffff);
  }
  st_16(boot + 510, 0xaa55);
  fail_read = fail_write = false;
  assert(f_mount(fs, "sdmc:", 1) == FR_OK);
  assert(fs->fs_type == (fat32 ? FS_FAT32 : FS_FAT16));
}

static void finish(FATFS *fs) {
  unsigned steps = 0;
  while (fs->free_clst > fs->n_fatent - 2) {
    unsigned before = reads;
    assert(f_getfree_step(fs) == FR_OK);
    assert(reads - before <= 1);  // One sector, never the full FAT.
    assert(++steps <= fs->fsize);
  }
}

static void mutation_test(bool fat32) {
  FATFS fs;
  mount_disk(&fs, fat32, false);
  assert(f_getfree_step(&fs) == FR_OK);
  assert(fs.free_clst == 0xffffffff && fs.space_scan_next > 10);
  DWORD partial = fs.space_scan_free;
  assert(put_fat(&fs, 10, 0xffffffff) == FR_OK);
  assert(fs.space_scan_free == partial - 1);
  assert(put_fat(&fs, 10, 11) == FR_OK);  // Allocated -> allocated.
  assert(fs.space_scan_free == partial - 1);
  assert(put_fat(&fs, 10, 0) == FR_OK);
  assert(fs.space_scan_free == partial);
  assert(put_fat(&fs, fs.n_fatent - 1, 0xffffffff) == FR_OK);
  assert(fs.space_scan_free == partial);  // Unscanned suffix.
  if (fat32) {
    assert(put_fat(&fs, 12, 0xf0000000) ==
           FR_OK);  // Reserved high bits ignored.
  }
  // Normal public file operations can interleave too. Their allocation uses
  // the same mutation hook, and successful sync must not publish a partial
  // count.
  FIL file;
  UINT transferred;
  assert(f_open(&file, "sdmc:/INTERLEAVE.BIN", FA_WRITE | FA_CREATE_NEW) ==
         FR_OK);
  assert(f_write(&file, "sample", 6, &transferred) == FR_OK &&
         transferred == 6);
  assert(f_close(&file) == FR_OK);
  assert(f_getfree_step(&fs) == FR_OK);
  assert(f_unlink("sdmc:/INTERLEAVE.BIN") == FR_OK);
  finish(&fs);
  DWORD counted = fs.free_clst;
  assert(counted == fs.n_fatent - 2 - (fat32 ? 2 : 1));
  unsigned before = reads;
  assert(f_getfree_step(&fs) == FR_OK && reads == before);
  // Compare against the independent, original full-scan implementation.
  fs.free_clst = 0xffffffff;
  DWORD full_count;
  FATFS *mounted = &fs;
  assert(f_getfree("sdmc:", &full_count, &mounted) == FR_OK);
  assert(full_count == counted);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  assert(f_getfree_step(&fs) == FR_INVALID_OBJECT);
}

static void failure_test(bool write_failure) {
  FATFS fs;
  mount_disk(&fs, true, false);
  assert(f_getfree_step(&fs) == FR_OK);
  if (write_failure) {
    assert(put_fat(&fs, 10, 0xffffffff) == FR_OK);
    fail_write = true;
  } else {
    fail_read = true;
  }
  assert(f_getfree_step(&fs) == FR_DISK_ERR);
  assert(fs.free_clst == 0xffffffff && fs.space_scan_next == 0xffffffff);
  unsigned before_reads = reads, before_writes = writes;
  assert(f_getfree_step(&fs) == FR_OK);
  assert(reads == before_reads && writes == before_writes);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  mount_disk(&fs, true, false);
  assert(fs.space_scan_next == 0);
  finish(&fs);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
}

int main(void) {
  image = calloc(SECTORS, 512);
  assert(image);
  mutation_test(false);
  mutation_test(true);
  failure_test(false);
  failure_test(true);
  FATFS fs;
  mount_disk(&fs, true, true);
  unsigned before = reads;
  assert(f_getfree_step(&fs) == FR_OK && reads == before);
  assert(fs.space_scan_next == 0);  // Valid FSInfo needs no scan.
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  free(image);
  puts(
      "Incremental FAT16/32 space: bounded steps, mutations, cached counts, "
      "errors and remount PASS");
}
