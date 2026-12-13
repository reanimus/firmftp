/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Core 0 calls this before waking core 1, with the MMU and IRQ dispatch off.
// The MCU model name is unavailable until later. CFG11_SOCINFO advertises
// CTR, LGR1 and LGR2 together on retail New 3DS, New 3DS XL and New 2DS XL.
static inline bool new3ds_supported(uint16_t socinfo) {
  return socinfo == 7;
}

void new3ds_init(void);
// The LGR2 memory map and controller access stay fixed across CPU modes.
bool new3ds_active(void);
bool new3ds_l2_available(void);
bool new3ds_high_clock(void);
// Application core only, outside callbacks, after a completed settings job.
bool new3ds_apply_boost(bool enabled);
bool new3ds_l2_enabled(void);
// Complete buffered writes before handing memory to a non-coherent observer.
void new3ds_outer_sync(void);
