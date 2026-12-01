/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>
#include <stdbool.h>

void platform_clock_init(void);
/**
 * Initialize the ARM11 heap and constructors after MMU/cache setup. Called once
 * per core by startup; secondary cores wait for core 0 before using the
 * runtime. No allocation is permitted before this handoff.
 */
void platform_runtime_init(void);
uint32_t platform_ticks(void);
uint32_t platform_ticks_per_ms(void);
void platform_check(uint32_t start, uint32_t ms, const char *reason);
__attribute__((noreturn)) void platform_fault(const char *reason);
void platform_delay_ms(uint32_t ms);
void platform_pxi_service(void);
extern bool platform_console_ready;
extern const char *platform_stage;
// Hardware waits poll an independent counter, never rely on the awaited IRQ.
#define PLATFORM_WAIT_WHILE(condition, milliseconds, reason)          \
  do {                                                                \
    const uint32_t platform_wait_start_ = platform_ticks();           \
    while (condition) {                                               \
      platform_check(platform_wait_start_, (milliseconds), (reason)); \
    }                                                                 \
  } while (0)
