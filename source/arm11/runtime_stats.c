/* SPDX-License-Identifier: GPL-3.0-only */
#include "runtime_stats.h"
#ifdef FIRMFTP_RUNTIME_STATS
#include "types.h"
#include "ipc_handler.h"
#include "lwipopts.h"
#include "platform.h"
#ifdef __3DS__
#include <malloc.h>
#endif

typedef struct {
  uint64_t ticks, samples;
  uint32_t longest;
} Timing;

static Timing loop, render, reads, writes, syncs, other;
static size_t current, peak, largest;

void runtime_allocated(size_t bytes) {
  current += bytes;
  if (current > peak) {
    peak = current;
  }
  if (bytes > largest) {
    largest = bytes;
  }
}

void runtime_freed(size_t bytes) {
  current -= bytes;
}

static void observe(Timing *timing, uint32_t elapsed) {
  ++timing->samples;
  timing->ticks += elapsed;
  if (elapsed > timing->longest) {
    timing->longest = elapsed;
  }
}

void runtime_loop(uint32_t tick) {
  static bool started;
  static uint32_t previous;
  if (started) {
    observe(&loop, tick - previous);
  }
  started = true;
  previous = tick;
}

void runtime_render(uint32_t ticks) {
  observe(&render, ticks);
}

void runtime_storage(uint32_t command, uint32_t ticks) {
  Timing *timing = command == IPC_CMD9_FREAD    ? &reads
                   : command == IPC_CMD9_FWRITE ? &writes
                   : command == IPC_CMD9_FSYNC  ? &syncs
                                                : &other;
  observe(timing, ticks);
}

#ifdef __3DS__
extern uint32_t __app_stack_start[], __app_stack_end[];
static const uint32_t pattern = 0x6b72a5cd;

void runtime_stack_init(void) {
  // Already on the downward-growing application stack. Leave the current
  // frame and a safety margin untouched. No library calls in this loop.
  uintptr_t sp;
  __asm__ volatile("mov %0, sp" : "=r"(sp)::"memory");
  if (sp > (uintptr_t)__app_stack_end ||
      sp < (uintptr_t)__app_stack_start + 64) {
    return;
  }
  for (volatile uint32_t *p = __app_stack_start; (uintptr_t)p < sp - 64; ++p) {
    *p = pattern;
  }
}

static void memory_report(EventLog *log) {
  volatile uint32_t *p = __app_stack_start;
  while ((uintptr_t)p < (uintptr_t)__app_stack_end && *p == pattern) {
    ++p;
  }
  size_t free_stack = (uintptr_t)p - (uintptr_t)__app_stack_start;
  size_t total = (uintptr_t)__app_stack_end - (uintptr_t)__app_stack_start;
  event_log(log,
            LOG_DEBUG,
            "runtime",
            "Application stack touched=%lu/%lu B untouched=%lu B",
            (unsigned long)(total - free_stack),
            (unsigned long)total,
            (unsigned long)free_stack);
  // newlib's top chunk can grow with sbrk. Interior holes are a proxy for
  // fragmentation, without probing the allocator with large allocations.
  struct mallinfo heap = mallinfo();
  event_log(log,
            LOG_DEBUG,
            "runtime",
            "Heap arena=%lu B allocated=%lu B free=%lu B free_blocks=%lu "
            "interior_free=%lu B",
            (unsigned long)heap.arena,
            (unsigned long)heap.uordblks,
            (unsigned long)heap.fordblks,
            (unsigned long)heap.ordblks,
            (unsigned long)(heap.fordblks >= heap.keepcost
                                ? heap.fordblks - heap.keepcost
                                : 0));
}

// There is exactly one asynchronous ARM9 owner. Time acceptance through
// observed completion, including scheduling delay. A refused begin must
// never displace the request in flight. Keep NAND work out of SD figures.
bool __real_PXI_beginCmd(u32 command, const u32 *args, u32 words);
bool __real_PXI_pollCmd(u32 *result);
static uint32_t pending_command, started_at;
static bool measuring;

bool __wrap_PXI_beginCmd(u32 command, const u32 *args, u32 words) {
  uint32_t start = platform_ticks();
  if (!__real_PXI_beginCmd(command, args, words)) {
    return false;
  }
  measuring = command != IPC_CMD9_NWM;
  pending_command = command;
  started_at = start;
  return true;
}

bool __wrap_PXI_pollCmd(u32 *result) {
  if (!__real_PXI_pollCmd(result)) {
    return false;
  }
  if (measuring) {
    measuring = false;
    runtime_storage(pending_command, platform_ticks() - started_at);
  }
  return true;
}
#endif

static void report_timing(EventLog *log, const char *name, Timing timing) {
  if (!timing.samples) {
    return;
  }
  uint64_t scale = platform_ticks_per_ms();
  event_log(log,
            LOG_DEBUG,
            "runtime",
            "%s samples=%llu mean_us=%llu max_us=%llu",
            name,
            (unsigned long long)timing.samples,
            (unsigned long long)(timing.ticks * 1000 / timing.samples / scale),
            (unsigned long long)(timing.longest * 1000ull / scale));
}

void runtime_report(EventLog *log, const NetIpResult *ip) {
#ifdef __3DS__
  memory_report(log);
#endif
  event_log(log,
            LOG_DEBUG,
            "runtime",
            "Guarded heap live=%lu B peak=%lu B largest_request=%lu B",
            (unsigned long)current,
            (unsigned long)peak,
            (unsigned long)largest);
  report_timing(log, "Main pump gap", loop);
  report_timing(log, "LVGL render", render);
  report_timing(log, "SD read", reads);
  report_timing(log, "SD write", writes);
  report_timing(log, "SD sync", syncs);
  report_timing(log, "SD other", other);
  if (ip) {
    event_log(log,
              LOG_DEBUG,
              "runtime",
              "Network current/peak/limit TX=%u/%u/%u pbuf=%lu/%lu/%u "
              "TCP_segments=%lu/%lu/%u heap_bytes=%lu/%lu/%u",
              ip->tx_depth,
              ip->tx_high,
              NET_IP_TX_SLOTS,
              (unsigned long)ip->pbuf_used,
              (unsigned long)ip->pbuf_high,
              (unsigned)PBUF_POOL_SIZE,
              (unsigned long)ip->tcp_seg_used,
              (unsigned long)ip->tcp_seg_high,
              (unsigned)MEMP_NUM_TCP_SEG,
              (unsigned long)ip->mem_used,
              (unsigned long)ip->mem_high,
              (unsigned)MEM_SIZE);
  }
}
#endif
