/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Fatal-path polling only. No allocation, IRQ waits, logging, or filesystem
 * calls. A healthy ARM9 handles cleanup in its ordinary application context. */
typedef struct {
    void *ctx;
    uint32_t (*ticks)(void *);
    bool (*ready)(void *);
    void (*send)(void *,uint32_t);
    bool (*receive)(void *,uint32_t *);
    uint32_t ticks_per_ms;
} M0PanicIo;
typedef enum {
    M0_PANIC_PREPARED, M0_PANIC_SEND_TIMEOUT, M0_PANIC_ACK_TIMEOUT,
    M0_PANIC_PEER_ERROR, M0_PANIC_PROTOCOL, M0_PANIC_ARGUMENT
} M0PanicResult;
M0PanicResult m0_panic_prepare(const M0PanicIo *,uint32_t command,uint32_t response_flag);
bool m0_panic_key_pressed(uint32_t keys,uint32_t mask,bool *released);
/* Never follow a corrupt SP into a heap, a different stack, or MMIO. */
uint32_t m0_panic_stack_words(uintptr_t sp,uintptr_t base,uintptr_t end,uint32_t limit);
