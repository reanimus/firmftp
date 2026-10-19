/* SPDX-License-Identifier: GPL-3.0-or-later
 * Register facts from libn3ds ccbb6a9 include/drivers/tmio.h and Calico
 * 81b75e3 include/calico/dev/tmio_regs.h. Local names keep host tests portable.
 * No registers outside the radio controller are accepted by the native adapter.
 */
#pragma once
#include <stdint.h>

enum {
  SDIO_REG_CMD = 0x000,
  SDIO_REG_PORT = 0x002,
  SDIO_REG_ARG = 0x004,
  SDIO_REG_STOP = 0x008,
  SDIO_REG_BLOCKS = 0x00a,
  SDIO_REG_RESPONSE = 0x00c,
  SDIO_REG_STATUS = 0x01c,
  SDIO_REG_MASK = 0x020,
  SDIO_REG_CLOCK = 0x024,
  SDIO_REG_LENGTH = 0x026,
  SDIO_REG_OPTION = 0x028,
  SDIO_REG_ERROR = 0x02c,
  SDIO_REG_FIFO = 0x030,
  SDIO_REG_SDIO_MODE = 0x034,
  SDIO_REG_SDIO_MASK = 0x038,
  SDIO_REG_DMA = 0x0d8,
  SDIO_REG_RESET = 0x0e0,
  SDIO_REG_REVISION = 0x0e2,
  SDIO_REG_EXT_SDIO = 0x0f4,
  SDIO_REG_EXT_MASK = 0x0fc,
  SDIO_REG_EXT_DAT3_MASK = 0x0fe,
  SDIO_REG_FIFO32 = 0x100,
  SDIO_REG_LENGTH32 = 0x104,
  SDIO_REG_BLOCKS32 = 0x108
};

#define SDIO_STAT_RESPONSE UINT32_C(0x00000001)
#define SDIO_STAT_DATA_END UINT32_C(0x00000004)
#define SDIO_STAT_ERRORS UINT32_C(0x807f0000)
#define SDIO_STAT_RX UINT32_C(0x01000000)
#define SDIO_STAT_TX UINT32_C(0x02000000)
#define SDIO_STAT_BUSY UINT32_C(0x40000000)
#define SDIO_CMD0 UINT16_C(0x0300)
#define SDIO_CMD3 UINT16_C(0x0403)
#define SDIO_CMD5 UINT16_C(0x0705)
#define SDIO_CMD7 UINT16_C(0x0507)
#define SDIO_CMD52 UINT16_C(0x0434)
#define SDIO_CMD53_WRITE UINT16_C(0x4c35)
#define SDIO_CMD53_READ UINT16_C(0x5c35)
// HCLK 67,027,964 Hz /256 = 261,827.984 Hz; one-bit mode during identification.
#define SDIO_OPTION_WIDTH1 UINT16_C(0x8000)
#define SDIO_CLOCK_DIV16 UINT16_C(0x0004)
#define SDIO_CLOCK_HZ 67027964u
#define SDIO_CLOCK_DIV256 UINT16_C(0x0040)
#define SDIO_CLOCK_ENABLE UINT16_C(0x0100)
