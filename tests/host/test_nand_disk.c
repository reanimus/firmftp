/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../libraries/libn3ds/source/arm9/fatfs/diskio.c"

static unsigned sd_reads, sd_writes, nand_reads;
static bool ready = true;
bool nwm_disk_ready(void) {
  return ready;
}
u32 nwm_disk_sectors(void) {
  return 1024;
}
bool nwm_disk_read(void *buffer, u32 sector, u32 count) {
  assert(sector == 3 && count == 1);
  ++nand_reads;
  memset(buffer, 0x55, 512);
  return ready;
}
bool TMIO_cardDetected(void) {
  return true;
}
void TIMER_sleepMs(u32 milliseconds) {
  (void)milliseconds;
}
u32 SDMMC_init(u8 device) {
  assert(device == SDMMC_DEV_CARD);
  return 0;
}
u8 SDMMC_getDiskStatus(u8 device) {
  assert(device == SDMMC_DEV_CARD);
  return 0;
}
u32 SDMMC_getSectors(u8 device) {
  assert(device == SDMMC_DEV_CARD);
  return 2048;
}
u32 SDMMC_readSectors(u8 device, u32 sector, void *buffer, u16 count) {
  assert(device == SDMMC_DEV_CARD && sector == 3 && count == 1);
  ++sd_reads;
  memset(buffer, 0x33, 512);
  return 0;
}
u32 SDMMC_writeSectors(u8 device, u32 sector, const void *buffer, u16 count) {
  assert(device == SDMMC_DEV_CARD && sector == 3 && count == 1 && buffer);
  ++sd_writes;
  return 0;
}
int main(void) {
  uint8_t buffer[512] = {0};
  DWORD sectors = 0;
  assert(disk_status(1) == STA_PROTECT && disk_initialize(1) == STA_PROTECT);
  assert(disk_read(1, buffer, 3, 1) == RES_OK && nand_reads == 1 && !sd_reads &&
         buffer[0] == 0x55);
  for (unsigned i = 0; i < 8; ++i) {
    assert(disk_write(1, buffer, 3, 1) == RES_WRPRT);
  }
  assert(!sd_writes);
  assert(disk_ioctl(1, GET_SECTOR_COUNT, &sectors) == RES_OK &&
         sectors == 1024);
  assert(disk_ioctl(1, CTRL_TRIM, buffer) == RES_WRPRT && !sd_writes);
  ready = false;
  assert(disk_initialize(1) == (STA_PROTECT | STA_NOINIT));
  assert(disk_ioctl(1, CTRL_SYNC, NULL) == RES_NOTRDY);
  assert(disk_read(2, buffer, 3, 1) == RES_PARERR &&
         disk_write(2, buffer, 3, 1) == RES_PARERR);
  assert(disk_initialize(0) == 0 && disk_read(0, buffer, 3, 1) == RES_OK &&
         sd_reads == 1);
  assert(disk_write(0, buffer, 3, 1) == RES_OK && sd_writes == 1);
  puts(
      "NAND disk: production dispatch refuses writes/trim, preserves SD device "
      "selection and reports private-volume protection PASS");
}
