/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Fatal-path polling only. No allocation, IRQ waits, logging, or filesystem
// calls. A healthy ARM9 handles cleanup in its ordinary application context.
typedef struct {
  void *ctx;
  uint32_t (*ticks)(void *);
  bool (*ready)(void *);
  void (*send)(void *, uint32_t);
  bool (*receive)(void *, uint32_t *);
  uint32_t ticks_per_ms;
} PlatformPanicIo;

typedef enum {
  PLATFORM_PANIC_PREPARED,
  PLATFORM_PANIC_SEND_TIMEOUT,
  PLATFORM_PANIC_ACK_TIMEOUT,
  PLATFORM_PANIC_PEER_ERROR,
  PLATFORM_PANIC_PROTOCOL,
  PLATFORM_PANIC_ARGUMENT
} PlatformPanicResult;

PlatformPanicResult platform_panic_prepare(const PlatformPanicIo *panic_io,
                                           uint32_t command,
                                           uint32_t response_flag);
bool platform_panic_key_pressed(uint32_t keys, uint32_t mask, bool *released);
// Never follow a corrupt SP into a heap, a different stack, or MMIO.
uint32_t platform_panic_stack_words(uintptr_t sp,
                                    uintptr_t base,
                                    uintptr_t end,
                                    uint32_t limit);
