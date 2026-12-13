/* SPDX-License-Identifier: GPL-3.0-only */
// Exercise the production transition with fake MMIO and deterministic wakeups.
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "arm11/drivers/cfg11.h"
#include "arm11/drivers/gic.h"
#define __getCpsr() 0u
#define __cpsid(mask) ((void)0)
#define __setCpsr_c(state) ((void)(state))
#include "arm11/drivers/interrupt.h"
#include "arm11/drivers/pdn.h"
#include "arm11/drivers/timer.h"
#include "util.h"

static Cfg11 original = {.socinfo = SOCINFO_CTR};
static Cfg11 retail = {.socinfo = SOCINFO_CTR | SOCINFO_LGR1 | SOCINFO_LGR2};
static Cfg11 *model;
static Pdn power;
static Timer mock_timer;
static Gicc mock_cpu;
static Gicd distributor;
static uint32_t controller[1024];
static void wake(void);
#undef L2C_BASE
#define L2C_BASE ((uintptr_t)controller)
#define getCfg11Regs() model
#define getPdnRegs() (&power)
#define getTimerRegs() (&mock_timer)
#define getGiccRegs() (&mock_cpu)
#define getGicdRegs() (&distributor)
#define __isb() ((void)0)
#define __wfi() wake()
#include "../../source/arm11/new3ds.c"

static unsigned wakeups, restarts, cleaned, invalidated, settled;
static bool timeout, stuck, wrong_mode;
static bool live;
static unsigned l1_cleans, requested_clock;
void cleanDCache(void) {
  assert(live);
  ++l1_cleans;
}
void runtime_test_barrier(void) {
  // The first barrier after enabling L2 must see a completed invalidation.
  if (controller[kControl / 4] && !l2_enabled && invalidated) {
    assert(!controller[kCacheSync / 4]);
  }
}
static jmp_buf trap;
static const char *fault;

void wait_cycles(uint32_t cycles) {
  assert(cycles >= 403 && power.lgr_cnt == 0x101);
  ++settled;
}

void platform_clock_init(void) {
  ++restarts;
}

uint32_t platform_ticks_per_ms(void) {
  return 1;
}

uint32_t platform_ticks(void) {
  return 0;
}

void platform_fault(const char *reason) {
  fault = reason;
  longjmp(trap, 1);
}

void platform_check(uint32_t start, uint32_t ms, const char *reason) {
  if (live && ms == 2000) {
    assert(!strcmp(reason, "SOC_CLOCK_ACK"));
    if (timeout && wakeups) {
      platform_fault(reason);
    }
    return;
  }
  assert(!start && ms == 100);
  if (stuck) {
    platform_fault(reason);
  }
  // Leave CACHE_SYNC marked busy after a way operation. The next phase
  // must observe that a sync command has overwritten the sentinel.
  assert(!controller[kCacheSync / 4]);
  assert(!live || l1_cleans);
  if (controller[kCleanWays / 4]) {
    assert(controller[kControl / 4] && !cleaned && !invalidated);
    cleaned = controller[kCleanWays / 4];
    controller[kCleanWays / 4] = 0;
  } else {
    assert(!controller[kControl / 4] && !invalidated);
    invalidated = controller[kInvalidateWays / 4];
    assert(invalidated);
    controller[kInvalidateWays / 4] = 0;
  }
  controller[kCacheSync / 4] = 1;
}

uint32_t TIMER_stop(void) {
  mock_timer.int_stat = mock_timer.counter = 0;
  return 0;
}

void TIMER_start(uint16_t divider, uint32_t ticks, uint8_t flags) {
  assert(divider == 256 && ticks == 2000 && flags == TIMER_IRQ_EN);
  mock_timer.counter = ticks;
}

static void wake(void) {
  assert(++wakeups == 1 && settled && mock_timer.counter);
  if (live) {
    assert(mock_cpu.primask == 0x10 && l1_cleans);
    assert(distributor.enable_set[2] == BIT(24));
    assert((distributor.target[22] & 0xff) == 1);
    assert(mock_timer.wd_load == 2000 && (mock_timer.wd_cnt & TIMER_IRQ_EN));
    assert(!(mock_timer.wd_cnt & WD_WD_MODE));
    assert(power.lgr_socmode == requested_clock);
    assert(!controller[kControl / 4]);
    if (!timeout) {
      power.lgr_socmode |= PDN_LGR_SOCMODE_ACK;
    }
    return;
  }
  assert(distributor.enable_set[0] == BIT(IRQ_TIMER));
  assert(power.lgr_socmode == SOCMODE_LGR2_804MHZ);
  if (timeout) {
    mock_timer.int_stat = 1;
  } else {
    power.lgr_socmode = PDN_LGR_SOCMODE_ACK |
                        (wrong_mode ? SOCMODE_CTR_268MHZ : SOCMODE_LGR2_804MHZ);
  }
}

static void reset(void) {
  memset(&power, 0, sizeof(power));
  memset(controller, 0, sizeof(controller));
  controller[kCacheId / 4] = 0x410000c8;
  model = &retail;
  live = l2_available = lgr2_active = l2_enabled = timeout = stuck =
      wrong_mode = false;
  wakeups = restarts = cleaned = invalidated = settled = 0;
}

static void expect_fault(const char *reason) {
  if (!setjmp(trap)) {
    new3ds_init();
    assert(false);
  }
  assert(!strcmp(fault, reason) && !new3ds_l2_enabled());
}

static void exercise_live_switch(void) {
  live = true;
  mock_cpu.primask = 0xf0;
  distributor.pri[22] = 0xf0e0d0c0;
  distributor.target[22] = 0x01020300;
  distributor.pri[7] = 0xf0c0f0f0;
  mock_timer.counter = 12345;
  for (unsigned i = 0; i < 8; ++i) {
    bool boost = (i % 2) != 0;
    requested_clock = boost ? SOCMODE_LGR2_804MHZ : SOCMODE_LGR2_268MHZ;
    wakeups = restarts = cleaned = invalidated = l1_cleans = 0;
    assert(new3ds_apply_boost(boost));
    assert(new3ds_active() && new3ds_l2_available());
    assert(new3ds_high_clock() == boost && new3ds_l2_enabled() == boost);
    assert(mock_timer.counter == 12345 && !mock_timer.wd_cnt && !restarts);
    assert(mock_cpu.primask == 0xf0 && distributor.pri[22] == 0xf0e0d0c0);
    assert(distributor.target[22] == 0x01020300 &&
           distributor.pri[7] == 0xf0c0f0f0);
    assert(distributor.enable_clear[2] == BIT(24));
    assert(invalidated == 0xffff && cleaned == (boost ? 0 : 0xffff));
    assert(new3ds_apply_boost(boost));
    assert(wakeups == 1 && l1_cleans == 1);
  }
  timeout = true;
  wakeups = cleaned = invalidated = 0;
  requested_clock = SOCMODE_LGR2_268MHZ;
  if (!setjmp(trap)) {
    new3ds_apply_boost(false);
    assert(false);
  }
  assert(!strcmp(fault, "SOC_CLOCK_ACK"));
}

int main(void) {
  reset();
  model = &original;
  new3ds_init();
  assert(!new3ds_active() && !new3ds_l2_enabled());
  assert(!new3ds_apply_boost(true) && !new3ds_apply_boost(false));
  assert(!settled && !wakeups && !power.lgr_cnt && !original.gpu_n3ds_cnt);
  for (unsigned id = 0; id < 256; ++id) {
    assert(new3ds_supported(id) == (id == 7));
  }

  reset();
  controller[kAuxControl / 4] = BIT(16);
  new3ds_init();
  assert(new3ds_active() && new3ds_l2_enabled());
  assert(wakeups == 1 && restarts == 1 && !cleaned && invalidated == 0xffff);
  assert(!power.lgr_cpu_cnt[2] && !power.lgr_cpu_cnt[3]);
  assert(!model->cdma_peripherals && model->gpu_n3ds_cnt);
  assert(!controller[kCacheSync / 4]);
  controller[kCacheSync / 4] = 7;
  new3ds_outer_sync();
  assert(!controller[kCacheSync / 4]);
  exercise_live_switch();

  reset();
  power.lgr_socmode = SOCMODE_LGR2_804MHZ;
  controller[kControl / 4] = 1;
  new3ds_init();
  assert(!wakeups && !restarts && cleaned == 0xff && invalidated == cleaned &&
         new3ds_l2_enabled());

  reset();
  power.lgr_socmode = SOCMODE_LGR2_268MHZ;
  controller[kCacheId / 4] = 0;
  new3ds_init();
  assert(new3ds_active() && !new3ds_l2_enabled() && !cleaned && !invalidated);
  assert(!controller[kControl / 4]);

  reset();
  power.lgr_socmode = 6;
  expect_fault("SOC_INITIAL_MODE");
  assert(!settled && !power.lgr_cnt);
  reset();
  timeout = true;
  expect_fault("SOC_CLOCK_ACK");
  reset();
  wrong_mode = true;
  expect_fault("SOC_CLOCK_MODE");
  reset();
  stuck = true;
  expect_fault("L2_MAINTENANCE");
  puts("New 3DS mode, timer fallback and cache maintenance PASS");
}
