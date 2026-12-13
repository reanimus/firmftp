/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "platform.h"
#include "legacy_config.h"
#include "arm.h"
#ifdef __ARM11__
#include "arm11/drivers/timer.h"
#include "arm11/console.h"
#include "drivers/gfx.h"
#include "arm11/fmt.h"
#include "build_id.h"
#else
#include "arm9/drivers/timer.h"
#endif

bool platform_console_ready;
const char *platform_stage = "BOOT";

void platform_clock_init(void) {
#ifdef __ARM11__
  // Private timer is not used by this revision's (disabled) kernel timers.
  // The /256 timebase uses the peripheral clock, independent of CPU mode.
  TIMER_start(256, UINT32_MAX, TIMER_AUTO_RELOAD);
#else
  // Timer0 /1024 cascades into timer1. Timer3 remains the donor sleep timer.
  TIMER_start(1, 0, TIMER_COUNT_UP);
  TIMER_start(0, 0, TIMER_PRESC_1024);
#endif
  uint32_t before = platform_ticks();
  for (unsigned i = 0; i < 100000; ++i) {
    if (platform_ticks() != before) {
      return;
    }
  }
  platform_fault("CLOCK_NOT_RUNNING");
}

uint32_t platform_ticks(void) {
#ifdef __ARM11__
  return UINT32_MAX - TIMER_getTicks();
#else
  uint16_t hi;
  uint16_t lo;
  uint16_t again;
  do {
    hi = TIMER_getTicks(1);
    lo = TIMER_getTicks(0);
    again = TIMER_getTicks(1);
  } while (hi != again);
  return ((uint32_t)hi << 16) | lo;
#endif
}

uint32_t platform_ticks_per_ms(void) {
#ifdef __ARM11__
  return (TIMER_BASE_FREQ + 255999u) / 256000u;
#else
  return (TIMER_BASE_FREQ + 1023999u) / 1024000u;
#endif
}

void platform_check(uint32_t start, uint32_t ms, const char *reason) {
  if (platform_expired(platform_ticks(), start, ms * platform_ticks_per_ms())) {
    platform_fault(reason);
  }
}

void platform_delay_ms(uint32_t ms) {
  uint32_t start = platform_ticks();
  while (!platform_expired(
      platform_ticks(), start, ms * platform_ticks_per_ms())) {
  }
}

__attribute__((noreturn)) void platform_fault(const char *reason) {
#ifdef __ARM11__
  __cpsid(if);
  if (platform_console_ready) {
    consoleInit(GFX_LCD_BOT, NULL);
    ee_printf(
        "\x1b[15;1HFAIL STOP\n%s\n%s\n%s\nNo retry. Photograph this screen.\n",
        FIRMFTP_BUILD_ID,
        platform_stage,
        reason);
  }
#else
  __setCpsr_c(__getCpsr() | PSR_I | PSR_F);
  (void)reason; /* ARM11's independently timed IPC wait preserves its stage. */
#endif
  // Terminal panic: no SD, IPC, LCD re-init, or recursive logging.
  for (;;) {
    __wfi();
  }
}
