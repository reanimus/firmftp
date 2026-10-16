/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
#include <stdbool.h>
void m0_clock_init(void);
uint32_t m0_ticks(void);
uint32_t m0_ticks_per_ms(void);
void m0_check(uint32_t start, uint32_t ms, const char *reason);
__attribute__((noreturn)) void m0_fault(const char *reason);
void m0_delay_ms(uint32_t ms);
void m0_pxi_service(void);
extern bool m0_console_ready;
extern const char *m0_stage;
/* Hardware waits poll an independent counter, never rely on the awaited IRQ. */
#define M0_WAIT_WHILE(condition, milliseconds, reason) do { \
    const uint32_t m0_wait_start_ = m0_ticks(); \
    while (condition) m0_check(m0_wait_start_, milliseconds, reason); \
} while (0)
