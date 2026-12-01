/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "types.h"
#include <stdlib.h>

// Only the native SDIO binding test uses this include path. Any CPU-level
// operation would cross its mocked hardware boundary and must fail the test.
#define __dsb() abort()
#define __cpsid(mask) abort()
static inline u32 __getCpsr(void) {
  abort();
}
static inline void __setCpsr_c(u32 state) {
  (void)state;
  abort();
}
