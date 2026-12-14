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
static unsigned fail_write_number, syncs, fail_sync_number;
static LBA_t write_order[16];
static unsigned writes_at_first_sync;
DSTATUS disk_initialize(BYTE drive) {
  return drive == 1 ? STA_PROTECT : 0;
}
DSTATUS disk_status(BYTE drive) {
  return disk_initialize(drive);
}
DRESULT disk_read(BYTE drive, BYTE *out, LBA_t sector, UINT count) {
  assert(drive <= 1 && count && sector < SECTORS && count <= SECTORS - sector);
  if (drive == 1) {
    assert(sector < 32);  // Mount must never probe the NAND FAT status.
  }
  reads += count;
  if (fail_read) {
    return RES_ERROR;
  }
  memcpy(out, image + sector * 512, count * 512);
  return RES_OK;
}
DRESULT disk_write(BYTE drive, const BYTE *in, LBA_t sector, UINT count) {
  assert(!drive && count && sector < SECTORS && count <= SECTORS - sector);
  if (writes < sizeof(write_order) / sizeof(write_order[0])) {
    write_order[writes] = sector;
  }
  writes += count;
  if (fail_write || writes == fail_write_number) {
    return RES_ERROR;
  }
  memcpy(image + sector * 512, in, count * 512);
  return RES_OK;
}
DRESULT disk_ioctl(BYTE drive, BYTE cmd, void *out) {
  (void)out;
  assert(!drive && cmd == CTRL_SYNC);
  if (++syncs == 1) {
    writes_at_first_sync = writes;
  }
  return syncs == fail_sync_number ? RES_ERROR : RES_OK;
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
  memcpy(image + (32 + (fat32 ? 600 : 300)) * 512, image + 32 * 512, 512);
  st_16(boot + 510, 0xaa55);
  fail_read = fail_write = false;
  writes = syncs = fail_sync_number = fail_write_number = 0;
  assert(f_mount(fs, "sdmc:", 1) == FR_OK);
  assert(fs->fs_type == (fat32 ? FS_FAT32 : FS_FAT16));
  assert(!fs->dirty_on_mount);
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
  if (write_failure) {
    // The dirty window still needs a flush. A failed unmount retains it.
    assert(f_mount(NULL, "sdmc:", 0) == FR_DISK_ERR);
    fail_write = false;
  }
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  mount_disk(&fs, true, false);
  assert(fs.space_scan_next == 0);
  finish(&fs);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
}

static void clean_shutdown_test(bool fat32) {
  FATFS fs;
  mount_disk(&fs, fat32, false);
  finish(&fs);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  assert(!writes && !syncs);  // Includes a completed free-space scan.

  const unsigned mirror = 32 + (fat32 ? 600 : 300);
  const BYTE mask = fat32 ? 0x08 : 0x80;
  BYTE *primary_flag = image + 32 * 512 + (fat32 ? 7 : 3);
  BYTE *mirror_flag = primary_flag + (mirror - 32) * 512;
  // Include a cleared hard-error bit and nonzero reserved bits.
  const BYTE original = fat32 ? 0xab : 0xbf;
  *primary_flag = *mirror_flag = original;
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK);
  assert(!fs.dirty_on_mount);

  // Make the first write a flush of the very sector containing FAT[1].
  assert(put_fat(&fs, 10, 0xffffffff) == FR_OK && !writes);
  assert(sync_window(&fs) == FR_OK);
  assert(syncs == 1 && writes_at_first_sync == 2 && writes == 4);
  assert(write_order[0] == 32 && write_order[1] == mirror);
  assert(write_order[2] == 32 && write_order[3] == mirror);
  assert(*primary_flag == (original & ~mask) && *mirror_flag == *primary_flag);
  assert(!memcmp(image + 32 * 512, image + mirror * 512, 512));
  assert(image[32 * 512 + 10 * (fat32 ? 4 : 2)] == 0xff);

  FIL file;
  assert(f_open(&file, "sdmc:/PROBE", FA_WRITE | FA_CREATE_NEW) == FR_OK);
  assert(f_sync(&file) == FR_OK);
  assert(f_mount(NULL, "sdmc:", 0) == FR_LOCKED);
  assert(f_close(&file) == FR_OK);
  assert(!(*primary_flag & mask) && !(*mirror_flag & mask));
  unsigned before = writes;
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  assert(writes == before + 2 && writes <= 16);
  assert(write_order[before] == mirror && write_order[before + 1] == 32);
  assert(*primary_flag == original && *mirror_flag == original);
}

static void boot_status_test(bool fat32) {
  FATFS fs;
  mount_disk(&fs, fat32, true);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  const unsigned offset = fat32 ? 65 : 37;
  image[offset] = 0xfe;  // Only bit 0 denotes a dirty mount.
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK && !fs.dirty_on_mount);
  if (fat32) {
    assert(fs.free_clst != UINT32_MAX);
  }
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);

  image[offset] |= 1;
  BYTE boot[512];
  memcpy(boot, image, sizeof(boot));
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK && fs.dirty_on_mount);
  assert(fs.free_clst == UINT32_MAX);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  assert(!writes && !syncs);
  assert(f_mount(&fs, "nwm:", 1) == FR_OK && !fs.dirty_on_mount);
  assert(f_mount(NULL, "nwm:", 0) == FR_OK);

  // A boot-only warning must survive a successful write without spreading
  // to the two initially clean FAT copies.
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK && fs.dirty_on_mount);
  assert(put_fat(&fs, 10, 0xffffffff) == FR_OK);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  assert(!memcmp(boot, image, sizeof(boot)));
  image[offset] &= 0xfe;
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK && !fs.dirty_on_mount);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
}

static void interrupted_shutdown_test(void) {
  FATFS fs;
  mount_disk(&fs, true, true);
  BYTE *first = image + 32 * 512 + 7;
  BYTE *second = image + 632 * 512 + 7;
  FIL file;
  UINT bytes;
  BYTE block[512] = {42};
  assert(f_open(&file, "sdmc:/DATA", FA_WRITE | FA_CREATE_NEW) == FR_OK);
  assert(f_write(&file, block, sizeof(block), &bytes) == FR_OK && bytes == 512);
  assert(f_close(&file) == FR_OK);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);

  // Overwriting a preallocated full sector bypasses the window entirely.
  writes = syncs = 0;
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK && !fs.dirty_on_mount);
  assert(f_open(&file, "sdmc:/DATA", FA_WRITE) == FR_OK);
  block[0]++;
  assert(f_write(&file, block, sizeof(block), &bytes) == FR_OK && bytes == 512);
  assert(writes == 3 && writes_at_first_sync == 2 && syncs == 1);
  assert(write_order[2] >= fs.database && !(*first & 8) && !(*second & 8));

  // Simulate a reset by re-registering the volume without closing the file.
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK);
  assert(fs.dirty_on_mount && fs.free_clst == UINT32_MAX);
  assert(f_unlink("sdmc:/DATA") == FR_OK);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  assert(!(*first & 8) && !(*second & 8));

  // A dirty mirror is sufficient, even when the primary claims clean.
  *first |= 8;
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK && fs.dirty_on_mount);
  assert(put_fat(&fs, 12, 0xffffffff) == FR_OK);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  assert(!(*first & 8) && !(*second & 8));

  assert(f_mount(&fs, "nwm:", 1) == FR_OK && !fs.dirty_on_mount);
  assert(f_open(&file, "nwm:/DATA", FA_WRITE) == FR_WRITE_PROTECTED);
  assert(f_mount(NULL, "nwm:", 0) == FR_OK);
}

static void status_failure_test(void) {
  FATFS fs;
  BYTE *first = image + 32 * 512 + 7;
  BYTE *second = image + 632 * 512 + 7;
  // Fail each dirty marker, the marker barrier, then ordinary FAT writes.
  for (unsigned failure = 0; failure <= 4; ++failure) {
    mount_disk(&fs, true, true);
    fail_write_number = failure;
    fail_sync_number = failure ? 0 : 1;
    assert(put_fat(&fs, 10, 0xffffffff) == FR_OK);
    assert(sync_window(&fs) == FR_DISK_ERR && fs.wflag);
    if (failure <= 3) {
      assert(!image[32 * 512 + 40] && !image[632 * 512 + 40]);
    }
    assert(sync_window(&fs) == FR_OK);
    assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
    assert(!(*first & 8) && !(*second & 8));
  }

  // Fail FSInfo writeback, the final filesystem sync, each clean marker
  // and the clean-marker barrier. None may silently certify the card.
  for (unsigned failure = 0; failure < 5; ++failure) {
    mount_disk(&fs, true, true);
    assert(put_fat(&fs, 10, 0xffffffff) == FR_OK);
    assert(sync_window(&fs) == FR_OK);
    if (failure == 0) {
      fs.fsi_flag = 1;
      fail_write_number = writes + 1;
    } else if (failure == 1 || failure == 4) {
      fail_sync_number = syncs + (failure == 1 ? 1 : 2);
    } else {
      fail_write_number = writes + failure - 1;
    }
    assert(f_mount(NULL, "sdmc:", 0) == FR_DISK_ERR);
    assert(!(*first & 8) && !(*second & 8));
    assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
    assert(!(*first & 8) && !(*second & 8));
  }
}

int main(void) {
  image = calloc(SECTORS, 512);
  assert(image);
  clean_shutdown_test(false);
  clean_shutdown_test(true);
  boot_status_test(false);
  boot_status_test(true);
  interrupted_shutdown_test();
  status_failure_test();
  puts(
      "SD FAT16/32 boot and FAT dirty state, interrupted writes, sync failures "
      "and NAND "
      "isolation PASS");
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
