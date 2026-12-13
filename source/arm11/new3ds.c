/* SPDX-License-Identifier: GPL-3.0-only */
#include "new3ds.h"
#include "platform.h"
#include "drivers/cache.h"
#include "arm11/drivers/cfg11.h"
#include "arm11/drivers/gic.h"
#include "arm11/drivers/interrupt.h"
#include "arm11/drivers/pdn.h"
#include "arm11/drivers/timer.h"
#include "util.h"
#include "arm.h"

// ARM PL310 TRM, register groups 0, 1 and 7. Use physical addresses during
// startup. The MMU subsequently maps this page as privileged device memory.
enum {
  kCacheId = 0x000,
  kControl = 0x100,
  kAuxControl = 0x104,
  kCacheSync = 0x730,
  kInvalidateWays = 0x77c,
  kCleanWays = 0x7bc
};

static bool lgr2_active, l2_available, l2_enabled;

bool new3ds_active(void) {
  return lgr2_active;
}

bool new3ds_l2_available(void) {
  return l2_available;
}

bool new3ds_high_clock(void) {
  return lgr2_active &&
         (getPdnRegs()->lgr_socmode & SOCMODE_MASK) == SOCMODE_LGR2_804MHZ;
}

bool new3ds_l2_enabled(void) {
  return l2_enabled;
}

static void cache_command(unsigned offset, uint32_t value, uint32_t busy) {
  volatile uint32_t *reg = (volatile uint32_t *)(uintptr_t)(L2C_BASE + offset);
  *reg = value;
  PLATFORM_WAIT_WHILE(*reg & busy, 100, "L2_MAINTENANCE");
}

static void sync_controller(void) {
  __dsb();
  cache_command(kCacheSync, 0, 1);
  __dsb();
}

void new3ds_outer_sync(void) {
  if (l2_enabled) {
    sync_controller();
  }
}

static void configure_cache(bool enable) {
  volatile uint32_t *registers = (volatile uint32_t *)L2C_BASE;
  // Check ARM implementer and PL310 part, ignoring revision. Preserve the
  // platform's RAM timings, way size and allocation/prefetch configuration.
  if ((registers[kCacheId / 4] & 0xff0003c0u) != 0x410000c0u) {
    return;
  }
  unsigned ways = (registers[kAuxControl / 4] & BIT(16)) ? 0xffff : 0xff;
  // At startup L1 data caching is off. At runtime the caller cleans L1
  // first, with interrupts masked and only outer-uncached writable data.
  // Never clean uninitialized tags or combine clean and invalidate.
  __dsb();
  if (registers[kControl / 4] & 1) {
    cache_command(kCleanWays, ways, ways);
    sync_controller();
    registers[kControl / 4] = 0;
    __dsb();
    if (registers[kControl / 4] & 1) {
      platform_fault("L2_DISABLE");
    }
  }
  // The retail 16-way controller needs all 0xffff bits. Wait for both
  // the by-way operation and CACHE_SYNC before enabling line fills.
  cache_command(kInvalidateWays, ways, ways);
  sync_controller();
  if (enable) {
    registers[kControl / 4] = 1;
  }
  __dsb();
  __isb();
  l2_enabled = (registers[kControl / 4] & 1) != 0;
}

static void switch_clock(Pdn *pdn, Gicd *distributor) {
  // All powered cores must be in WFI for a mode transition. The donor has
  // routed PDN IRQ 88 to core 0. Also arm the banked private timer as a
  // second wake source, so a missing ACK cannot strand the CPU in WFI.
  // Startup masks IRQ dispatch until after setupMmu and IRQ_init.
  Timer *timer = getTimerRegs();
  TIMER_stop();
  distributor->pending_clear[0] = BIT(IRQ_TIMER);
  distributor->pri[IRQ_TIMER / 4] = 0;
  distributor->enable_set[0] = BIT(IRQ_TIMER);
  getGiccRegs()->primask = 0xf0;
  distributor->ctrl = 1;
  TIMER_start(256, 2000 * platform_ticks_per_ms(), TIMER_IRQ_EN);
  __dsb();
  pdn->lgr_socmode = SOCMODE_LGR2_804MHZ;
  __dsb();
  while (!(pdn->lgr_socmode & PDN_LGR_SOCMODE_ACK)) {
    if (timer->int_stat || !timer->counter) {
      platform_fault("SOC_CLOCK_ACK");
    }
    __wfi();
  }
  uint16_t mode = pdn->lgr_socmode;
  pdn->lgr_socmode = mode;
  distributor->enable_clear[0] = BIT(IRQ_TIMER);
  TIMER_stop();
  distributor->pending_clear[0] = BIT(IRQ_TIMER);
  distributor->pending_clear[2] = BIT(IRQ_PDN % 32);
  platform_clock_init();
  if ((mode & SOCMODE_MASK) != SOCMODE_LGR2_804MHZ) {
    platform_fault("SOC_CLOCK_MODE");
  }
}

void new3ds_init(void) {
  Cfg11 *cfg = getCfg11Regs();
  if (!new3ds_supported(cfg->socinfo)) {
    return;
  }
  Pdn *pdn = getPdnRegs();
  unsigned mode = pdn->lgr_socmode & SOCMODE_MASK;
  if (mode != SOCMODE_CTR_268MHZ && mode != SOCMODE_LGR2_268MHZ &&
      mode != SOCMODE_LGR2_804MHZ) {
    platform_fault("SOC_INITIAL_MODE");
  }
  // Follow libn3ds's LGR2 power sequence without waking cores 2/3 or
  // redirecting DMA. Mode 5 also exposes the upper 128 MiB of FCRAM.
  pdn->lgr_cnt = PDN_LGR_CNT_L2C_EN | PDN_LGR_CNT_WRAM_EXT_EN;
  wait_cycles(403);
  if (mode != SOCMODE_LGR2_804MHZ) {
    switch_clock(pdn, getGicdRegs());
  }
  cfg->gpu_n3ds_cnt = GPU_N3DS_CNT_TEX_FIX | GPU_N3DS_CNT_N3DS_MODE;
  __dsb();
  lgr2_active = true;
  if (pdn->lgr_cnt & PDN_LGR_CNT_L2C_EN) {
    configure_cache(true);
    l2_available = l2_enabled;
  }
}

// IRQ_init clears the startup routing. Temporarily admit only the mode
// completion and a timer wakeup at highest priority. Keep unrelated IRQs
// pending, and leave the application's free-running private timer untouched.
static void change_clock(Pdn *pdn, uint16_t target) {
  Gicd *gic = getGicdRegs();
  Gicc *cpu = getGiccRegs();
  Timer *timer = getTimerRegs();
  const unsigned pdn_bit = BIT(IRQ_PDN % 32);
  const unsigned pdn_index = IRQ_PDN / 4;
  const unsigned watchdog_index = IRQ_WATCHDOG / 4;
  const unsigned watchdog_shift = (IRQ_WATCHDOG % 4) * 8;
  const uint32_t mask = cpu->primask;
  const uint32_t priority = gic->pri[pdn_index];
  const uint32_t routing = gic->target[pdn_index];
  const uint32_t timer_priority = gic->pri[watchdog_index];

  // TIMER_init already enabled IRQ 30 in timer mode. The synchronous sleep
  // helpers cannot run concurrently with a settings change on this core.
  pdn->lgr_socmode = pdn->lgr_socmode;
  timer->wd_cnt = 0;
  timer->wd_int_stat = 1;
  gic->pending_clear[0] = BIT(IRQ_WATCHDOG);
  gic->pending_clear[IRQ_PDN / 32] = pdn_bit;
  static_assert(IRQ_PDN % 4 == 0);
  gic->pri[pdn_index] = priority & ~0xffu;
  gic->target[pdn_index] = (routing & ~0xffu) | BIT(0);
  gic->pri[watchdog_index] = timer_priority & ~(0xffu << watchdog_shift);
  gic->enable_set[IRQ_PDN / 32] = pdn_bit;
  cpu->primask = 0x10;
  timer->wd_load = 2000 * platform_ticks_per_ms();
  timer->wd_cnt = (255u << TIMER_PRESC_SHIFT) | WD_TIMER_MODE |
                  TIMER_SINGLE_SHOT | TIMER_IRQ_EN | TIMER_EN;
  uint32_t start = platform_ticks();
  __dsb();
  pdn->lgr_socmode = target;
  __dsb();
  while (!(pdn->lgr_socmode & PDN_LGR_SOCMODE_ACK)) {
    platform_check(start, 2000, "SOC_CLOCK_ACK");
    __wfi();
  }
  uint16_t mode = pdn->lgr_socmode;
  pdn->lgr_socmode = mode;
  timer->wd_cnt = 0;
  timer->wd_int_stat = 1;
  __dsb();
  gic->enable_clear[IRQ_PDN / 32] = pdn_bit;
  gic->pending_clear[IRQ_PDN / 32] = pdn_bit;
  gic->pending_clear[0] = BIT(IRQ_WATCHDOG);
  gic->pri[pdn_index] = priority;
  gic->target[pdn_index] = routing;
  gic->pri[watchdog_index] = timer_priority;
  cpu->primask = mask;
  __dsb();
  __isb();
  if ((mode & SOCMODE_MASK) != target) {
    platform_fault("SOC_CLOCK_MODE");
  }
}

bool new3ds_apply_boost(bool enabled) {
  if (!lgr2_active) {
    return false;
  }
  bool boost = enabled && l2_available;
  if (new3ds_high_clock() == boost && l2_enabled == boost) {
    return boost == enabled;
  }

  // Core 1 stays in WFI in libn3ds core1Standby. Never enter CTR mode:
  // both LGR2 frequencies preserve the GPU flags and FCRAM mappings.
  uint32_t state = enterCriticalSection();
  cleanDCache();
  __dsb();
  new3ds_outer_sync();
  if (l2_enabled && !boost) {
    configure_cache(false);
  }
  if (new3ds_high_clock() != boost) {
    change_clock(getPdnRegs(),
                 boost ? SOCMODE_LGR2_804MHZ : SOCMODE_LGR2_268MHZ);
  }
  if (boost && !l2_enabled) {
    configure_cache(true);
    // Keep the switch atomic if the controller refuses to enable.
    if (!l2_enabled) {
      change_clock(getPdnRegs(), SOCMODE_LGR2_268MHZ);
    }
  }
  __dsb();
  __isb();
  leaveCriticalSection(state);
  return new3ds_high_clock() == enabled && l2_enabled == enabled;
}
