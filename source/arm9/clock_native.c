/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "types.h"
#include "drivers/cache.h"
#include "fs.h"

static const volatile u32 *clock_word;
u32 firmftp_set_clock(u32 address) {
  // The reserved FCRAM arena is the only supported shared clock destination.
  if ((address & 31) || address < 0x20000000u || address > 0x201fffe0u) {
    return RES_INVALID_ARG;
  }
  clock_word = (const volatile u32 *)address;
  return RES_OK;
}

u32 get_fattime(void) {
  if (!clock_word) {
    return 0; /* Invalid/unknown time, never a fabricated constant. */
  }
  invalidateDCacheRange((const void *)clock_word, 32);
  return *clock_word;
}
