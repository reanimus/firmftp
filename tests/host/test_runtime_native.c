/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "../../source/arm11/runtime_native.c"

char *fake_heap_start;
char *fake_heap_end;
char __newlib_heap_start[32];
char __newlib_heap_end[32];
static unsigned current_core;
static unsigned constructors;
static unsigned barriers;
static unsigned waits;
static bool finish_primary;
static jmp_buf timeout_jump;

u32 __getCpuId(void) {
  return current_core;
}

void __libc_init_array(void) {
  assert(current_core == 0 && !runtime_ready);
  assert(fake_heap_start == __newlib_heap_start);
  assert(fake_heap_end == __newlib_heap_end);
  assert(barriers == 0);
  ++constructors;
}

void runtime_test_barrier(void) {
  assert(constructors == 1);
  if (current_core == 0) {
    assert(!runtime_ready);  // Constructor writes precede ready publication.
  } else {
    assert(runtime_ready);  // Acquire barrier precedes returning to startup.
  }
  ++barriers;
}

uint32_t platform_ticks(void) {
  return 123;
}

void platform_check(uint32_t start, uint32_t milliseconds, const char *reason) {
  assert(current_core == 1 && !runtime_ready);
  assert(start == 123 && milliseconds == 2000);
  assert(strcmp(reason, "RUNTIME_CORE_SYNC") == 0);
  ++waits;
  if (!finish_primary) {
    longjmp(timeout_jump, 1);
  }
  // Exercise a secondary arriving first without a host data race. Complete
  // core 0's real startup function at the wait boundary, then resume core 1.
  current_core = 0;
  platform_runtime_init();
  current_core = 1;
}

static void reset(void) {
  runtime_ready = false;
  fake_heap_start = fake_heap_end = NULL;
  constructors = barriers = waits = 0;
}

int main(void) {
  reset();
  current_core = 0;
  platform_runtime_init();
  assert(runtime_ready && constructors == 1 && barriers == 1);
  current_core = 1;
  platform_runtime_init();
  assert(constructors == 1 && barriers == 2 && waits == 0);

  reset();
  current_core = 1;
  finish_primary = true;
  platform_runtime_init();
  assert(runtime_ready && constructors == 1 && barriers == 2 && waits == 1);

  reset();
  finish_primary = false;
  if (!setjmp(timeout_jump)) {
    platform_runtime_init();
    assert(false);
  }
  assert(!runtime_ready && constructors == 0 && barriers == 0 && waits == 1);
  assert(fake_heap_start == NULL && fake_heap_end == NULL);
  puts("runtime startup ordering PASS");
  return 0;
}
