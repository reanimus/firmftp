/* SPDX-License-Identifier: GPL-3.0-only */
// Mount the production FatFs on a sparse, synthetic FAT32 disk. Invalid BPBs
// must be rejected before any write or invalid sector request; no media is
// used.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"

#define SECTOR_BYTES 512u
#define DISK_SECTORS 70000u
#define FAT_SECTORS 600u
#define RESERVED_SECTORS 32u
#define ROOT_SECTOR (RESERVED_SECTORS + 2 * FAT_SECTORS)

static BYTE boot_sector[SECTOR_BYTES];
static BYTE fat_first[SECTOR_BYTES], fat_second[SECTOR_BYTES];
static BYTE root_sector[SECTOR_BYTES], file_sector[SECTOR_BYTES];
static unsigned written_sectors, invalid_reads, invalid_writes;

// Only these sectors are needed by the valid four-byte file control. All other
// in-range sectors read as zero; unexpected writes fail the test immediately.
static BYTE *backing_sector(LBA_t sector) {
  switch (sector) {
    case 0:
      return boot_sector;
    case RESERVED_SECTORS:
      return fat_first;
    case RESERVED_SECTORS + FAT_SECTORS:
      return fat_second;
    case ROOT_SECTOR:
      return root_sector;
    case ROOT_SECTOR + 1:
      return file_sector;
    default:
      return NULL;
  }
}

DSTATUS disk_initialize(BYTE drive) {
  return drive ? STA_NOINIT : 0;
}
DSTATUS disk_status(BYTE drive) {
  return disk_initialize(drive);
}

DRESULT disk_read(BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
  if (drive || !count || sector >= DISK_SECTORS ||
      count > DISK_SECTORS - sector) {
    ++invalid_reads;
    return RES_PARERR;
  }
  for (UINT i = 0; i < count; ++i) {
    BYTE *source = backing_sector(sector + i);
    if (source) {
      memcpy(buffer + i * SECTOR_BYTES, source, SECTOR_BYTES);
    } else {
      memset(buffer + i * SECTOR_BYTES, 0, SECTOR_BYTES);
    }
  }
  return RES_OK;
}

DRESULT disk_write(BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
  if (drive || !count || sector >= DISK_SECTORS ||
      count > DISK_SECTORS - sector) {
    ++invalid_writes;
    return RES_PARERR;
  }
  written_sectors += count;
  for (UINT i = 0; i < count; ++i) {
    BYTE *destination = backing_sector(sector + i);
    assert(destination);
    memcpy(destination, buffer + i * SECTOR_BYTES, SECTOR_BYTES);
  }
  return RES_OK;
}

DRESULT disk_ioctl(BYTE drive, BYTE command, void *buffer) {
  (void)buffer;
  return !drive && command == CTRL_SYNC ? RES_OK : RES_PARERR;
}

DWORD get_fattime(void) {
  return (46u << 25) | (12u << 21) | (1u << 16);
}
void *ff_memalloc(UINT bytes) {
  return malloc(bytes);
}
void ff_memfree(void *buffer) {
  free(buffer);
}

static void store16(BYTE *output, unsigned value) {
  output[0] = (BYTE)value;
  output[1] = (BYTE)(value >> 8);
}
static void store32(BYTE *output, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    output[i] = (BYTE)(value >> (i * 8));
  }
}

static void prepare_volume(uint32_t fat_sectors, BYTE sectors_per_cluster) {
  memset(boot_sector, 0, sizeof(boot_sector));
  memset(fat_first, 0, sizeof(fat_first));
  memset(root_sector, 0, sizeof(root_sector));
  memset(file_sector, 0, sizeof(file_sector));
  written_sectors = invalid_reads = invalid_writes = 0;
  boot_sector[0] = 0xeb;
  boot_sector[1] = 0x3c;
  boot_sector[2] = 0x90;
  memcpy(boot_sector + 3, "MSDOS5.0", 8);
  store16(boot_sector + 11, SECTOR_BYTES);
  boot_sector[13] = sectors_per_cluster;
  store16(boot_sector + 14, RESERVED_SECTORS);
  boot_sector[16] = 2;
  boot_sector[21] = 0xf8;
  store32(boot_sector + 32, DISK_SECTORS);
  store32(boot_sector + 36, fat_sectors);
  store32(boot_sector + 44, 2);
  memcpy(boot_sector + 82, "FAT32   ", 8);
  boot_sector[510] = 0x55;
  boot_sector[511] = 0xaa;
  store32(fat_first, 0x0ffffff8);
  store32(fat_first + 4, 0xffffffff);
  store32(fat_first + 8, 0x0fffffff);
  memcpy(fat_second, fat_first, sizeof(fat_first));
}

static void reject_geometry(uint32_t fat_sectors, BYTE sectors_per_cluster) {
  prepare_volume(fat_sectors, sectors_per_cluster);
  FATFS filesystem;
  assert(f_mount(&filesystem, "sdmc:", 1) == FR_NO_FILESYSTEM);
  assert(!written_sectors && !invalid_reads && !invalid_writes);
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
}

static void valid_volume(void) {
  prepare_volume(FAT_SECTORS, 1);
  FATFS filesystem;
  FIL file;
  UINT transferred;
  BYTE received[4];
  assert(f_mount(&filesystem, "sdmc:", 1) == FR_OK);
  assert(f_open(&file, "sdmc:/PROBE.BIN", FA_WRITE | FA_CREATE_NEW) == FR_OK);
  assert(f_write(&file, "test", 4, &transferred) == FR_OK && transferred == 4);
  assert(f_sync(&file) == FR_OK);
  assert(f_close(&file) == FR_OK);
  assert(f_open(&file, "sdmc:/PROBE.BIN", FA_READ) == FR_OK);
  assert(f_read(&file, received, sizeof(received), &transferred) == FR_OK);
  assert(transferred == sizeof(received) && !memcmp(received, "test", 4));
  assert(f_close(&file) == FR_OK);
  assert(written_sectors && !invalid_reads && !invalid_writes);
  assert(!memcmp(fat_first, fat_second, sizeof(fat_first)));
  assert(f_mount(NULL, "sdmc:", 0) == FR_OK);
}

int main(void) {
  valid_volume();
  // 0x80000258 wraps the two-FAT area to the normal value while retaining a
  // huge per-FAT offset. The old code mounted it and tried invalid writes.
  const uint32_t invalid_fat_sizes[] = {0, 0x200000, 0x80000258, UINT32_MAX};
  for (unsigned i = 0;
       i < sizeof(invalid_fat_sizes) / sizeof(invalid_fat_sizes[0]);
       ++i) {
    reject_geometry(invalid_fat_sizes[i], 1);
  }
  // Zero previously reached __builtin_clz(0) with cached shifts enabled.
  const BYTE invalid_cluster_sizes[] = {0, 3, 255};
  for (unsigned i = 0; i < sizeof(invalid_cluster_sizes); ++i) {
    reject_geometry(FAT_SECTORS, invalid_cluster_sizes[i]);
  }
  valid_volume();  // Rejected mounts must not poison later valid ones.
  puts(
      "FatFs geometry: oversized FATs and invalid cluster sizes rejected "
      "without writes; valid read/write/sync control PASS");
}
