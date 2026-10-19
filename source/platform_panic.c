/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "platform_panic.h"

PlatformPanicResult platform_panic_prepare(const PlatformPanicIo *panic_io,
                                           uint32_t command,
                                           uint32_t response_flag) {
  if (!panic_io || !panic_io->ticks || !panic_io->ready || !panic_io->send ||
      !panic_io->receive || !panic_io->ticks_per_ms ||
      panic_io->ticks_per_ms > UINT32_MAX / 5000u || !response_flag ||
      (command & response_flag)) {
    return PLATFORM_PANIC_ARGUMENT;
  }
  uint32_t start = panic_io->ticks(panic_io->ctx);
  while (!panic_io->ready(panic_io->ctx)) {
    if ((uint32_t)(panic_io->ticks(panic_io->ctx) - start) >=
        100u * panic_io->ticks_per_ms) {
      return PLATFORM_PANIC_SEND_TIMEOUT;
    }
  }
  panic_io->send(panic_io->ctx,
                 command); /* One request, no speculative retries/reset. */
  start = panic_io->ticks(panic_io->ctx);
  bool header = true, matched = false;
  while ((uint32_t)(panic_io->ticks(panic_io->ctx) - start) <
         5000u * panic_io->ticks_per_ms) {
    uint32_t word;
    if (!panic_io->receive(panic_io->ctx, &word)) {
      continue;
    }
    if (header) {
      if (!(word & response_flag)) {
        return PLATFORM_PANIC_PROTOCOL;
      }
      matched = word == (response_flag | command);
    } else if (matched) {
      return word ? PLATFORM_PANIC_PEER_ERROR : PLATFORM_PANIC_PREPARED;
    }
    // An interrupted ordinary command may reply first; consume both words
    // without treating its result as the cleanup acknowledgement.
    header = !header;
  }
  return PLATFORM_PANIC_ACK_TIMEOUT;
}

bool platform_panic_key_pressed(uint32_t keys, uint32_t mask, bool *released) {
  if (!(keys & mask)) {
    *released = true;
  }
  return *released && (keys & mask) != 0;
}

uint32_t platform_panic_stack_words(uintptr_t sp,
                                    uintptr_t base,
                                    uintptr_t end,
                                    uint32_t limit) {
  if (base >= end || sp < base || sp >= end || sp % 4) {
    return 0;
  }
  uintptr_t words = (end - sp) / 4;
  return words > limit ? limit : (uint32_t)words;
}
