/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "types.h"
#include "m0_platform.h"
#include "m0_config.h"
#include "arm.h"
#ifdef __ARM11__
#include "arm11/drivers/timer.h"
#include "arm11/console.h"
#include "arm11/fmt.h"
#include "build_id.h"
#else
#include "arm9/drivers/timer.h"
#endif

bool m0_console_ready;
const char *m0_stage = "BOOT";

void m0_clock_init(void)
{
#ifdef __ARM11__
    /* Private timer is not used by this revision's (disabled) kernel timers.
       /256 counter wraps after ~8192s at the donor's 268MHz CPU clock. */
    TIMER_start(256, UINT32_MAX, TIMER_AUTO_RELOAD);
#else
    /* Timer0 /1024 cascades into timer1. Timer3 remains the donor sleep timer. */
    TIMER_start(1, 0, TIMER_COUNT_UP);
    TIMER_start(0, 0, TIMER_PRESC_1024);
#endif
    uint32_t before = m0_ticks();
    for (unsigned i = 0; i < 100000; ++i)
        if (m0_ticks() != before) return;
    m0_fault("CLOCK_NOT_RUNNING");
}

uint32_t m0_ticks(void)
{
#ifdef __ARM11__
    return UINT32_MAX - TIMER_getTicks();
#else
    uint16_t hi, lo, again;
    do { hi = TIMER_getTicks(1); lo = TIMER_getTicks(0); again = TIMER_getTicks(1); }
    while (hi != again);
    return ((uint32_t)hi << 16) | lo;
#endif
}

uint32_t m0_ticks_per_ms(void)
{
#ifdef __ARM11__
    return (TIMER_BASE_FREQ + 255999u) / 256000u;
#else
    return (TIMER_BASE_FREQ + 1023999u) / 1024000u;
#endif
}

void m0_check(uint32_t start, uint32_t ms, const char *reason)
{
    if (m0_expired(m0_ticks(), start, ms * m0_ticks_per_ms())) m0_fault(reason);
}

void m0_delay_ms(uint32_t ms)
{
    uint32_t start = m0_ticks();
    while (!m0_expired(m0_ticks(), start, ms * m0_ticks_per_ms())) { }
}

__attribute__((noreturn)) void m0_fault(const char *reason)
{
#ifdef __ARM11__
    __cpsid(if);
    if (m0_console_ready) {
        ee_printf("\x1b[15;1HFAIL STOP\n%s\n%s\n%s\nNo retry. Photograph this screen.\n", M0_BUILD_ID, m0_stage, reason);
    }
#else
    __setCpsr_c(__getCpsr() | PSR_I | PSR_F);
    (void)reason; /* ARM11's independently timed IPC wait preserves its stage. */
#endif
    /* Terminal panic: no SD, IPC, LCD re-init, or recursive logging. */
    for (;;) __wfi();
}
