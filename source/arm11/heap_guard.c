/* SPDX-License-Identifier: GPL-3.0-only */
#include "runtime_stats.h"
// Debug-only guards around the single newlib heap. These wrappers add metadata
// and red zones; they do not manage a separate pool or replace newlib
// allocation.
#ifndef NDEBUG
#include "debug.h"
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern char *fake_heap_start;
extern char *fake_heap_end;
void *__real_malloc(size_t size);
void __real_free(void *pointer);

static const uint8_t guard_bytes[16] = {0x79,
                                        0x18,
                                        0xb4,
                                        0x62,
                                        0xea,
                                        0x93,
                                        0x25,
                                        0xcf,
                                        0xa1,
                                        0x5e,
                                        0xd8,
                                        0x37,
                                        0x04,
                                        0xbd,
                                        0x6a,
                                        0xf0};

typedef struct {
  uintptr_t allocation;
  size_t allocation_bytes;
  size_t requested_bytes;
  uintptr_t checksum;
} HeapGuardHeader;

// Metadata precedes the front red zone. Its checksum detects accidental damage
// before corrupted lengths/pointers are used. This is a diagnostic, not a
// security boundary against deliberately forged allocation headers.
static uintptr_t header_checksum(const HeapGuardHeader *header,
                                 uintptr_t user_address) {
  return header->allocation ^ header->allocation_bytes ^
         header->requested_bytes ^ user_address ^ UINT32_C(0x91e10da5);
}

static bool heap_contains(uintptr_t address, size_t bytes) {
  uintptr_t start = (uintptr_t)fake_heap_start;
  uintptr_t end = (uintptr_t)fake_heap_end;
  return end > start && address >= start && address <= end &&
         bytes <= end - address;
}

static void *guard_allocate(size_t alignment, size_t bytes) {
  const size_t prefix = sizeof(HeapGuardHeader) + sizeof(guard_bytes);
  size_t total;
  if (alignment < _Alignof(max_align_t)) {
    alignment = _Alignof(max_align_t);
  }
  if (__builtin_add_overflow(bytes, prefix + sizeof(guard_bytes), &total) ||
      __builtin_add_overflow(total, alignment - 1, &total)) {
    errno = ENOMEM;
    return NULL;
  }
  if (!heap_contains((uintptr_t)fake_heap_start, total)) {
    errno = ENOMEM;
    return NULL;
  }
  uint8_t *allocation = __real_malloc(total);
  if (!allocation) {
    return NULL;
  }
  if (!heap_contains((uintptr_t)allocation, total)) {
    panicMsg("Heap backing outside reserved FCRAM!");
  }
  // The validated allocation includes alignment padding, so this addition
  // cannot overflow the heap range. The header can be unaligned: use memcpy.
  uintptr_t address = ((uintptr_t)allocation + prefix + alignment - 1) &
                      ~(uintptr_t)(alignment - 1);
  uint8_t *user = (uint8_t *)address;
  HeapGuardHeader header = {.allocation = (uintptr_t)allocation,
                            .allocation_bytes = total,
                            .requested_bytes = bytes};
  header.checksum = header_checksum(&header, address);
  memcpy(user - prefix, &header, sizeof(header));
  memcpy(user - sizeof(guard_bytes), guard_bytes, sizeof(guard_bytes));
  memcpy(user + bytes, guard_bytes, sizeof(guard_bytes));
#ifdef FIRMFTP_RUNTIME_STATS
  runtime_allocated(bytes);
#endif
  return user;
}

static HeapGuardHeader guard_validate(void *pointer) {
  uintptr_t address = (uintptr_t)pointer;
  const size_t prefix = sizeof(HeapGuardHeader) + sizeof(guard_bytes);
  if (address < prefix || !heap_contains(address - prefix, prefix)) {
    panicMsg("Invalid heap pointer!");
  }
  uint8_t *user = pointer;
  HeapGuardHeader header;
  memcpy(&header, user - prefix, sizeof(header));
  if (header.checksum != header_checksum(&header, address) ||
      !heap_contains(header.allocation, header.allocation_bytes) ||
      header.allocation > address - prefix) {
    panicMsg("Heap metadata corrupted!");
  }
  size_t offset = address - header.allocation;
  if (offset > header.allocation_bytes ||
      header.allocation_bytes - offset < sizeof(guard_bytes) ||
      header.requested_bytes >
          header.allocation_bytes - offset - sizeof(guard_bytes)) {
    panicMsg("Heap size corrupted!");
  }
  if (memcmp(user - sizeof(guard_bytes), guard_bytes, sizeof(guard_bytes))) {
    panicMsg("Heap underflow!");
  }
  if (memcmp(user + header.requested_bytes, guard_bytes, sizeof(guard_bytes))) {
    panicMsg("Heap overflow!");
  }
  return header;
}

void *__wrap_malloc(size_t bytes) {
  return guard_allocate(_Alignof(max_align_t), bytes);
}

void *__wrap_aligned_alloc(size_t alignment, size_t bytes) {
  // Match the C aligned_alloc contract, including a size multiple of alignment.
  if (!alignment || (alignment & (alignment - 1)) || bytes % alignment) {
    errno = EINVAL;
    return NULL;
  }
  return guard_allocate(alignment, bytes);
}

void *__wrap_calloc(size_t count, size_t bytes) {
  size_t total;
  if (__builtin_mul_overflow(count, bytes, &total)) {
    errno = ENOMEM;
    return NULL;
  }
  void *pointer = __wrap_malloc(total);
  if (pointer) {
    memset(pointer, 0, total);
  }
  return pointer;
}

void __wrap_free(void *pointer) {
  if (!pointer) {
    return;
  }
  HeapGuardHeader header = guard_validate(pointer);
#ifdef FIRMFTP_RUNTIME_STATS
  runtime_freed(header.requested_bytes);
#endif
  __real_free((void *)header.allocation);
}

void *__wrap_realloc(void *pointer, size_t bytes) {
  if (!pointer) {
    return __wrap_malloc(bytes);
  }
  HeapGuardHeader header = guard_validate(pointer);
  if (!bytes) {
    __wrap_free(pointer);
    return NULL;
  }
  // On failure the old allocation and its contents remain owned by the caller.
  void *replacement = __wrap_malloc(bytes);
  if (!replacement) {
    return NULL;
  }
  size_t copied =
      bytes < header.requested_bytes ? bytes : header.requested_bytes;
  memcpy(replacement, pointer, copied);
  __wrap_free(pointer);
  return replacement;
}
#endif
