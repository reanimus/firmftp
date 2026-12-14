/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../libraries/libn3ds/source/arm9/fatfs/diskio.c"
#include "drivers/pxi.h"
static Pxi test_pxi;
#define getPxiRegs() (&test_pxi)
#include "../../source/arm9/sd_eject.c"
#undef getPxiRegs
// As in the ARM9 Thumb build, omit ARM-only CPSR helpers on the host.
#define __thumb__ 1
#include "drivers/tmio_config.h"

// Exercise the real card-detect IRQ and transfer waits with register images.
static Tmio controllers[2];
#define getTmioRegs(index) (&controllers[(index)])
#include "../../libraries/libn3ds/source/drivers/tmio.c"
#undef getTmioRegs
void IRQ_registerIsr(Interrupt id, IrqIsr isr) {
  (void)id;
  (void)isr;
}
void IRQ_unregisterIsr(Interrupt id) {
  (void)id;
}
void wait_cycles(u32 cycles) {
  (void)cycles;
}
uint32_t platform_ticks(void) {
  return 0;
}
static unsigned checks;
void platform_check(uint32_t start, uint32_t ms, const char *reason) {
  (void)start;
  assert(ms == 2000 && !strcmp(reason, "TMIO_RESPONSE") && !checks++);
  controllers[1].sd_status = STATUS_REMOVE;
  tmioIsr(IRQ_TMIO3);
  // The IRQ must persist even if the physical slot already reads present.
  controllers[1].sd_status = STATUS_DETECT;
}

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
  controllers[1].sd_status = STATUS_REMOVE;
  tmioIsr(IRQ_TMIO3);
  controllers[1].sd_status = 0;
  assert(disk_initialize(0) & STA_NODISK);
  assert(!sd_eject_poll() && !test_pxi.sync_sent);
  controllers[1].sd_status = STATUS_DETECT;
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
  controllers[0].sd_status = STATUS_REMOVE;
  tmioIsr(IRQ_TMIO1);
  assert(!sd_eject_poll());
  // Pull during a command, then simulate reinsertion before the next poll.
  TmioPort port = {0};
  TMIO_initPort(&port, TMIO_CARD_PORT);
  assert(TMIO_sendCommand(&port, 13, 0) == STATUS_ERR_DATA_TIMEOUT);
  assert(checks == 1 && !controllers[1].sd_fifo32_cnt);
  controllers[1].sd_status = STATUS_DETECT;
  assert(TMIO_sendCommand(&port, 17, 0) == STATUS_ERR_DATA_TIMEOUT);
  assert(controllers[1].sd_cmd == 13);
  assert(sd_eject_poll() && test_pxi.sync_sent == SD_EJECT_SIGNAL);
  assert(disk_status(0) & STA_NODISK);
  assert(disk_initialize(0) & STA_NODISK);
  assert(disk_read(0, buffer, 3, 1) == RES_NOTRDY && sd_reads == 1);
  assert(disk_write(0, buffer, 3, 1) == RES_NOTRDY && sd_writes == 1);
  assert(disk_ioctl(0, CTRL_SYNC, NULL) == RES_NOTRDY);
  ready = true;
  assert(disk_read(1, buffer, 3, 1) == RES_OK && nand_reads == 2);
  // Simulate a fresh launch with a missed edge and an empty slot.
  removed = false;
  test_pxi.sync_sent = 0;
  controllers[1].sd_status = 0;
  assert(sd_eject_poll() && test_pxi.sync_sent == SD_EJECT_SIGNAL);
  puts(
      "NAND disk: production dispatch refuses writes/trim, preserves SD device "
      "selection, detects hot removal and rejects reinserted media PASS");
}
