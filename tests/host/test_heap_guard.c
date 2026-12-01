/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>

// Exercise the production wrappers with bounded backing storage and controlled
// allocation failures. The fake allocator verifies the original base is freed.
#include "../../source/arm11/heap_guard.c"

static _Alignas(4096) uint8_t backing[32 * 1024 * 1024];
char *fake_heap_start = (char *)backing;
char *fake_heap_end = (char *)backing + sizeof(backing);
static size_t used;
static void *live[128];
static unsigned live_count, frees, allocation_calls;
static bool fail_allocate;
static bool expect_panic;
static const char *panic_reason;
static jmp_buf panic_jump;

void *__real_malloc(size_t bytes) {
  ++allocation_calls;
  if (fail_allocate || bytes > sizeof(backing) - used) {
    errno = ENOMEM;
    return NULL;
  }
  assert(live_count < sizeof(live) / sizeof(live[0]));
  void *result = backing + used;
  used = (used + bytes + 15) & ~(size_t)15;
  assert(used <= sizeof(backing));
  live[live_count++] = result;
  memset(result, 0xcc, bytes);
  return result;
}

void __real_free(void *pointer) {
  for (unsigned i = 0; i < live_count; ++i) {
    if (live[i] == pointer) {
      live[i] = live[--live_count];
      ++frees;
      return;
    }
  }
  assert(!"Guard wrapper freed an unknown/shifted pointer");
}

[[noreturn]] void panicMsg(const char *message) {
  assert(expect_panic);
  panic_reason = message;
  longjmp(panic_jump, 1);
}

static void reset(void) {
  assert(live_count == 0);
  used = frees = allocation_calls = 0;
  fail_allocate = expect_panic = false;
  errno = 0;
}

static void expect_invalid_free(void *pointer, const char *reason) {
  unsigned freed_before = frees;
  expect_panic = true;
  if (!setjmp(panic_jump)) {
    __wrap_free(pointer);
    assert(!"Invalid free returned instead of panicking");
  }
  expect_panic = false;
  assert(!strcmp(panic_reason, reason) && frees == freed_before);
}

static void test_alignment_and_large_buffers(void) {
  reset();
  for (size_t alignment = 1; alignment <= 4096; alignment *= 2) {
    size_t bytes = alignment * 3;
    uint8_t *pointer = __wrap_aligned_alloc(alignment, bytes);
    assert(pointer && (uintptr_t)pointer % alignment == 0);
    memset(pointer, 0x73, bytes);
    __wrap_free(pointer);
  }
  // A normal NAND extraction buffer exceeds the donor's old 512 KiB guard cap.
  uint8_t *large = __wrap_aligned_alloc(32, 16 * 1024 * 1024);
  assert(large && (uintptr_t)large % 32 == 0);
  memset(large, 0x98, 16 * 1024 * 1024);
  __wrap_free(large);
  uint8_t *ordinary = __wrap_malloc(83);
  assert(ordinary && (uintptr_t)ordinary % _Alignof(max_align_t) == 0);
  memset(ordinary, 0x41, 83);
  __wrap_free(ordinary);
  assert(live_count == 0);
}

static void test_invalid_requests_and_failure(void) {
  reset();
  assert(!__wrap_aligned_alloc(0, 32) && errno == EINVAL);
  assert(!__wrap_aligned_alloc(3, 33) && errno == EINVAL);
  assert(!__wrap_aligned_alloc(32, 33) && errno == EINVAL);
  assert(!__wrap_malloc(SIZE_MAX) && errno == ENOMEM);
  assert(!__wrap_calloc(SIZE_MAX, 2) && errno == ENOMEM);
  assert(!__wrap_aligned_alloc((SIZE_MAX / 2) + 1, 0) && errno == ENOMEM);
  assert(!__wrap_malloc(sizeof(backing)) && errno == ENOMEM);
  assert(allocation_calls == 0);
  fail_allocate = true;
  assert(!__wrap_malloc(32));
  assert(!__wrap_aligned_alloc(32, 64));
  assert(!__wrap_calloc(16, 4));
  assert(live_count == 0 && frees == 0);
  __wrap_free(NULL);
}

static void test_calloc_and_realloc(void) {
  reset();
  uint8_t *pointer = __wrap_calloc(13, 7);
  assert(pointer);
  for (size_t i = 0; i < 91; ++i) {
    assert(pointer[i] == 0);
    pointer[i] = (uint8_t)i;
  }
  fail_allocate = true;
  assert(!__wrap_realloc(pointer, 8192));
  assert(frees == 0 && live_count == 1);
  fail_allocate = false;
  uint8_t *grown = __wrap_realloc(pointer, 8192);
  assert(grown && frees == 1);
  for (size_t i = 0; i < 91; ++i) {
    assert(grown[i] == (uint8_t)i);
  }
  uint8_t *shrunk = __wrap_realloc(grown, 16);
  assert(shrunk && frees == 2);
  for (size_t i = 0; i < 16; ++i) {
    assert(shrunk[i] == (uint8_t)i);
  }
  assert(!__wrap_realloc(shrunk, 0) && frees == 3);
  __wrap_free(__wrap_realloc(NULL, 83));
  __wrap_free(__wrap_malloc(0));
  __wrap_free(__wrap_aligned_alloc(32, 0));
  assert(live_count == 0);
}

static void test_damage_detection(void) {
  reset();
  uint8_t *pointer = __wrap_aligned_alloc(32, 64);
  assert(pointer);
  pointer[-1] ^= 1;
  expect_invalid_free(pointer, "Heap underflow!");
  pointer[-1] ^= 1;
  pointer[64] ^= 1;
  expect_invalid_free(pointer, "Heap overflow!");
  pointer[64] ^= 1;

  const size_t prefix = sizeof(HeapGuardHeader) + sizeof(guard_bytes);
  HeapGuardHeader saved;
  memcpy(&saved, pointer - prefix, sizeof(saved));
  (pointer - prefix)[0] ^= 1;
  expect_invalid_free(pointer, "Heap metadata corrupted!");
  memcpy(pointer - prefix, &saved, sizeof(saved));

  HeapGuardHeader damaged = saved;
  damaged.requested_bytes = SIZE_MAX;
  damaged.checksum = header_checksum(&damaged, (uintptr_t)pointer);
  memcpy(pointer - prefix, &damaged, sizeof(damaged));
  expect_invalid_free(pointer, "Heap size corrupted!");
  damaged = saved;
  damaged.allocation = (uintptr_t)fake_heap_end;
  damaged.checksum = header_checksum(&damaged, (uintptr_t)pointer);
  memcpy(pointer - prefix, &damaged, sizeof(damaged));
  expect_invalid_free(pointer, "Heap metadata corrupted!");
  memcpy(pointer - prefix, &saved, sizeof(saved));
  expect_invalid_free(backing + 1, "Invalid heap pointer!");
  expect_invalid_free(&saved, "Invalid heap pointer!");
  __wrap_free(pointer);
  assert(live_count == 0);
}

int main(void) {
  test_alignment_and_large_buffers();
  test_invalid_requests_and_failure();
  test_calloc_and_realloc();
  test_damage_detection();
  puts(
      "Heap guards: aligned/large buffers, red zones, metadata bounds, OOM, "
      "overflow and realloc ownership PASS");
  return 0;
}
