// Exercise the pinned FatFs implementation on an in-memory FAT12 volume.
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"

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
  return RES_OK;
}

DRESULT disk_write(BYTE p, const BYTE *b, LBA_t s, UINT n) {
  if (p || s >= 100 || n > 100 - s) {
    return RES_PARERR;
  }
  memcpy(disk[s], b, n * 512);
  return RES_OK;
}

DRESULT disk_ioctl(BYTE p, BYTE cmd, void *b) {
  (void)b;
  return !p && cmd == CTRL_SYNC ? RES_OK : RES_PARERR;
}

void *ff_memalloc(UINT n) {
  return malloc(n);
}

void ff_memfree(void *p) {
  free(p);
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
  FATFS fs;
  FILINFO info;
  DIR dir;
  FIL file;
  b[37] = 0x01;  // FAT12 shares the FAT16 boot status byte.
  assert(f_mount(&fs, "sdmc:", 1) == FR_OK);
  assert(fs.fs_type == FS_FAT12 && fs.dirty_on_mount);
  assert(f_stat("sdmc:/", &info) == FR_OK && (info.fattrib & AM_DIR) &&
         !info.fname[0]);
  assert(f_opendir(&dir, "sdmc:/") == FR_OK);
  assert(f_readdir(&dir, &info) == FR_OK && !info.fname[0]);
  assert(f_closedir(&dir) == FR_OK);
  assert(f_mkdir("sdmc:/Shared files") == FR_OK);
  // Stat through an alias echoes SFN; enumeration is required for LFN checks.
  assert(f_stat("sdmc:/SHARED~1", &info) == FR_OK &&
         !strcmp(info.fname, "SHARED~1"));
  assert(f_opendir(&dir, "sdmc:/") == FR_OK);
  assert(f_readdir(&dir, &info) == FR_OK);
  assert(!strcmp(info.fname, "Shared files") &&
         !strcmp(info.altname, "SHARED~1"));
  assert(f_closedir(&dir) == FR_OK);
  assert(f_stat("sdmc:/Missing", &info) == FR_NO_FILE);
  assert(f_open(&file, "sdmc:/file.bin", FA_CREATE_NEW | FA_WRITE) == FR_OK);
  assert(f_close(&file) == FR_OK);
  assert(f_stat("sdmc:/file.bin", &info) == FR_OK && !(info.fattrib & AM_DIR));
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
  assert(b[37] == 0x01);
  puts(
      "FatFs: SD root stat/list, long-name alias and missing/non-directory "
      "checks PASS");
}
