/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "m1_sdio.h"
#include "m1_tmio_regs.h"
#include "m0_platform.h"
#include "arm.h"
#include "drivers/tmio.h"
#include "drivers/tmio_config.h"
#include "arm11/drivers/gpio.h"
#include "arm11/drivers/interrupt.h"
#include "arm11/drivers/mcu.h"
#include <string.h>

static_assert(TMIO1_REGS_BASE==0x10122000u, "M1 owns physical TMIO2 only");
static_assert(TMIO_C2_MAP==0u, "Preserve M0 ARM9 SD ownership");
static_assert(STATUS_MASK_ERR==M1_STAT_ERRORS, "TMIO error mask provenance");
static_assert((CMD_RESP_R5|CMD_DATA_EN|CMD_SEC_SDIO|53)==M1_CMD53_WRITE, "CMD53 flags");
static_assert((CMD_RESP_R5|CMD_DATA_EN|CMD_SEC_SDIO|CMD_DATA_R|53)==M1_CMD53_READ, "CMD53 read flags");
static_assert((CMD_RESP_NONE|0)==M1_CMD0 && (CMD_RESP_R6|3)==M1_CMD3 &&
              (CMD_RESP_R4|5)==M1_CMD5 && (CMD_RESP_R1b|7)==M1_CMD7 &&
              (CMD_RESP_R5|52)==M1_CMD52, "SDIO response encodings");
static_assert(OPTION_BUS_WIDTH1==M1_OPTION_WIDTH1 && OPTION_BUS_WIDTH4==0, "SDIO bus width");
static_assert(TMIO_HCLK==M1_CLOCK_HZ && SD_CLK_DIV_16==M1_CLOCK_DIV16, "Data clock");
static_assert(SD_CLK_DIV_256==M1_CLOCK_DIV256 && SD_CLK_EN==M1_CLOCK_ENABLE, "SDIO clock");
static_assert(offsetof(Tmio,sd_fifo)==M1_REG_FIFO, "16-bit FIFO offset");
static_assert(offsetof(Tmio,sd_status)==M1_REG_STATUS, "Status access offset");

typedef struct { bool (*service)(void); void (*stage)(M1Stage); } Context;
static uint16_t read16(void *ctx,uint16_t off)
{
    (void)ctx;
    if(off!=M1_REG_PORT && off!=M1_REG_REVISION && off!=M1_REG_FIFO && off!=M1_REG_CLOCK && off!=M1_REG_OPTION)
        m0_fault("M1_BAD_READ16");
    return *(volatile uint16_t *)(uintptr_t)(TMIO1_REGS_BASE+off);
}
static uint32_t read32(void *ctx,uint16_t off)
{
    (void)ctx;
    if(off!=M1_REG_STATUS && off!=M1_REG_ERROR && off!=M1_REG_RESPONSE)
        m0_fault("M1_BAD_READ32");
    return *(volatile uint32_t *)(uintptr_t)(TMIO1_REGS_BASE+off);
}
static void write16(void *ctx,uint16_t off,uint16_t value)
{
    (void)ctx;
    switch(off) {
    case M1_REG_CMD: case M1_REG_PORT: case M1_REG_STOP: case M1_REG_BLOCKS:
    case M1_REG_ARG: case M1_REG_ARG+2: case M1_REG_STATUS: case M1_REG_STATUS+2:
    case M1_REG_MASK: case M1_REG_MASK+2:
    case M1_REG_CLOCK: case M1_REG_LENGTH: case M1_REG_OPTION: case M1_REG_FIFO:
    case M1_REG_SDIO_MODE: case M1_REG_SDIO_MASK: case M1_REG_DMA:
    case M1_REG_RESET: case M1_REG_EXT_SDIO: case M1_REG_EXT_MASK:
    case M1_REG_EXT_DAT3_MASK: case M1_REG_FIFO32: case M1_REG_LENGTH32:
    case M1_REG_BLOCKS32: break;
    default: m0_fault("M1_BAD_WRITE16");
    }
    *(volatile uint16_t *)(uintptr_t)(TMIO1_REGS_BASE+off)=value;
    __dsb();
}
static uint32_t ticks(void *ctx) { (void)ctx; return m0_ticks(); }
static bool service(void *ctx) { return ((Context *)ctx)->service(); }
static void progress(void *ctx,M1Stage s) { ((Context *)ctx)->stage(s); }
static void reset(void *ctx,bool asserted)
{
    (void)ctx;
    GPIO_write(GPIO_ATHEROS_NRST,asserted ? 0:1);
    __dsb();
}
static void select_atheros(void *ctx)
{
    (void)ctx;
    GPIO_write(GPIO_WIFI_IFACE_SEL,0);
    __dsb();
}
M1Error m1_probe_native(M1Result *result,bool (*pump)(void),void (*notify)(M1Stage))
{ return m1_session_native(result,pump,notify,NULL,NULL); }
M1Error m1_session_native(M1Result *result,bool (*pump)(void),void (*notify)(M1Stage),M1Continuation run,void *task)
{
    memset(result,0,sizeof(*result));
    /* Only the operator's MCU model 1 (Old 3DS XL) is authorized as M1 target.
       Other variants stop before any radio or host register writes. */
    if(MCU_getSystemModel()!=1) return result->error=M1_UNSUPPORTED_MODEL;
    IRQ_disable(IRQ_TMIO2);
    IRQ_disable(IRQ_TMIO2_IRQ);
    Context ctx={pump,notify};
    const M1Io io={&ctx,read16,read32,write16,ticks,service,progress,
                   reset,select_atheros,m0_ticks_per_ms()};
    return m1_session(&io,result,run,task);
}
