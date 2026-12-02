/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Single ARM11 app-context owner. Private bounded allocation arena, no IRQ use.
#define FF_WPA_HEAP_BYTES (128u * 1024u)
void *ff_wpa_malloc(size_t n);
void *ff_wpa_realloc(void *p, size_t n);
void ff_wpa_free(void *p);
char *ff_wpa_strdup(const char *s);
size_t ff_wpa_heap_used(void);
size_t ff_wpa_heap_high(void);
void ff_wpa_clock(uint32_t ms);
/** Dispatch at most 16 due timers in application context. If supplied, the
 * predicate is checked before each callback; false leaves remaining timers
 * registered for a later pass. Callbacks may queue native work, so readiness
 * must be rechecked even within one pass. */
void ff_wpa_run_timers(bool (*can_dispatch)(void *), void *ctx);
void ff_wpa_cancel_timers(void);
void ff_wpa_set_random(int (*fn)(void *, uint8_t *, size_t), void *ctx);
void ff_wpa_crypto_poll(bool (*fn)(void *), void *ctx);
bool ff_wpa_crypto_step(void);
