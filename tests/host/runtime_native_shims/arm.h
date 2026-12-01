/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "types.h"

// Native startup tests observe ordering without executing ARM instructions.
u32 __getCpuId(void);
#define __dsb runtime_test_barrier
void runtime_test_barrier(void);
