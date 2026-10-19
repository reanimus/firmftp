/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sdio.h"
#include "sdio_tmio_regs.h"
#include "platform.h"
#include "arm.h"
#include "drivers/tmio.h"
#include "drivers/tmio_config.h"
#include "arm11/drivers/gpio.h"
#include "arm11/drivers/interrupt.h"
#include "arm11/drivers/mcu.h"
#include <string.h>

static_assert(TMIO1_REGS_BASE == 0x10122000u, "SDIO owns physical TMIO2 only");
static_assert(TMIO_C2_MAP == 0u, "Preserve ARM9 SD ownership");
static_assert(STATUS_MASK_ERR == SDIO_STAT_ERRORS,
              "TMIO error mask provenance");
static_assert((CMD_RESP_R5 | CMD_DATA_EN | CMD_SEC_SDIO | 53) ==
                  SDIO_CMD53_WRITE,
              "CMD53 flags");
static_assert((CMD_RESP_R5 | CMD_DATA_EN | CMD_SEC_SDIO | CMD_DATA_R | 53) ==
                  SDIO_CMD53_READ,
              "CMD53 read flags");
static_assert((CMD_RESP_NONE | 0) == SDIO_CMD0 &&
                  (CMD_RESP_R6 | 3) == SDIO_CMD3 &&
                  (CMD_RESP_R4 | 5) == SDIO_CMD5 &&
                  (CMD_RESP_R1b | 7) == SDIO_CMD7 &&
                  (CMD_RESP_R5 | 52) == SDIO_CMD52,
              "SDIO response encodings");
static_assert(OPTION_BUS_WIDTH1 == SDIO_OPTION_WIDTH1 && OPTION_BUS_WIDTH4 == 0,
              "SDIO bus width");
static_assert(TMIO_HCLK == SDIO_CLOCK_HZ && SD_CLK_DIV_16 == SDIO_CLOCK_DIV16,
              "Data clock");
static_assert(SD_CLK_DIV_256 == SDIO_CLOCK_DIV256 &&
                  SD_CLK_EN == SDIO_CLOCK_ENABLE,
              "SDIO clock");
static_assert(offsetof(Tmio, sd_fifo) == SDIO_REG_FIFO, "16-bit FIFO offset");
static_assert(offsetof(Tmio, sd_status) == SDIO_REG_STATUS,
              "Status access offset");

typedef struct {
  bool (*service)(void);
  void (*stage)(SdioStage);
} Context;

static uint16_t read16(void *ctx, uint16_t off) {
  (void)ctx;
  if (off != SDIO_REG_PORT && off != SDIO_REG_REVISION &&
      off != SDIO_REG_FIFO && off != SDIO_REG_CLOCK && off != SDIO_REG_OPTION) {
    platform_fault("SDIO_BAD_READ16");
  }
  return *(volatile uint16_t *)(uintptr_t)(TMIO1_REGS_BASE + off);
}

static uint32_t read32(void *ctx, uint16_t off) {
  (void)ctx;
  if (off != SDIO_REG_STATUS && off != SDIO_REG_ERROR &&
      off != SDIO_REG_RESPONSE) {
    platform_fault("SDIO_BAD_READ32");
  }
  return *(volatile uint32_t *)(uintptr_t)(TMIO1_REGS_BASE + off);
}

static void write16(void *ctx, uint16_t off, uint16_t value) {
  (void)ctx;
  switch (off) {
    case SDIO_REG_CMD:
    case SDIO_REG_PORT:
    case SDIO_REG_STOP:
    case SDIO_REG_BLOCKS:
    case SDIO_REG_ARG:
    case SDIO_REG_ARG + 2:
    case SDIO_REG_STATUS:
    case SDIO_REG_STATUS + 2:
    case SDIO_REG_MASK:
    case SDIO_REG_MASK + 2:
    case SDIO_REG_CLOCK:
    case SDIO_REG_LENGTH:
    case SDIO_REG_OPTION:
    case SDIO_REG_FIFO:
    case SDIO_REG_SDIO_MODE:
    case SDIO_REG_SDIO_MASK:
    case SDIO_REG_DMA:
    case SDIO_REG_RESET:
    case SDIO_REG_EXT_SDIO:
    case SDIO_REG_EXT_MASK:
    case SDIO_REG_EXT_DAT3_MASK:
    case SDIO_REG_FIFO32:
    case SDIO_REG_LENGTH32:
    case SDIO_REG_BLOCKS32:
      break;
    default:
      platform_fault("SDIO_BAD_WRITE16");
  }
  *(volatile uint16_t *)(uintptr_t)(TMIO1_REGS_BASE + off) = value;
  __dsb();
}

static uint32_t ticks(void *ctx) {
  (void)ctx;
  return platform_ticks();
}

static bool service(void *ctx) {
  return ((Context *)ctx)->service();
}

static void progress(void *ctx, SdioStage s) {
  ((Context *)ctx)->stage(s);
}

static void reset(void *ctx, bool asserted) {
  (void)ctx;
  GPIO_write(GPIO_ATHEROS_NRST, asserted ? 0 : 1);
  __dsb();
}

static void select_atheros(void *ctx) {
  (void)ctx;
  GPIO_write(GPIO_WIFI_IFACE_SEL, 0);
  __dsb();
}

SdioError sdio_probe_native(SdioResult *result,
                            bool (*pump)(void),
                            void (*notify)(SdioStage)) {
  return sdio_session_native(result, pump, notify, NULL, NULL);
}

SdioError sdio_session_native(SdioResult *result,
                              bool (*pump)(void),
                              void (*notify)(SdioStage),
                              SdioContinuation run,
                              void *task) {
  memset(result, 0, sizeof(*result));
  // Only the operator's MCU model 1 (Old 3DS XL) is validated SDIO target.
  // Other variants stop before any radio or host register writes.
  if (MCU_getSystemModel() != 1) {
    return result->error = SDIO_UNSUPPORTED_MODEL;
  }
  IRQ_disable(IRQ_TMIO2);
  IRQ_disable(IRQ_TMIO2_IRQ);
  Context ctx = {pump, notify};
  const SdioIo io = {&ctx,
                     read16,
                     read32,
                     write16,
                     ticks,
                     service,
                     progress,
                     reset,
                     select_atheros,
                     platform_ticks_per_ms()};
  return sdio_session(&io, result, run, task);
}
