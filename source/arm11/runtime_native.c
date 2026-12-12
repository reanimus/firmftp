/* SPDX-License-Identifier: GPL-3.0-only */
#include "runtime_stats.h"
#include "types.h"
#include "arm.h"
#include "platform.h"

extern char *fake_heap_start;
extern char *fake_heap_end;
extern char __newlib_heap_start[];
extern char __newlib_heap_end[];
extern void __libc_init_array(void);

// BSS is cleared before secondary cores pass the MMU synchronization point.
// After setupMmu(), all participating cores use shared, coherent AXI mappings.
static volatile bool runtime_ready;

void platform_runtime_init(void) {
  if (__getCpuId() == 0) {
    // newlib's _sbrk_r consults these bounds on its first allocation. This
    // single heap serves ordinary and aligned allocations, including the
    // metadata of the graphics-only VRAM allocator.
    fake_heap_start = __newlib_heap_start;
    fake_heap_end = __newlib_heap_end;
#ifdef FIRMFTP_RUNTIME_STATS
    runtime_stack_init();
#endif
    __libc_init_array();
    __dsb();
    runtime_ready = true;
  } else {
    // setupMmu releases other cores before constructors run. Keep their kernel
    // startup behind publication of initialized heap and C++ allocator state.
    PLATFORM_WAIT_WHILE(!runtime_ready, 2000, "RUNTIME_CORE_SYNC");
    __dsb();
  }
}
