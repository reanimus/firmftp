/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Single ARM11 app-context owner. Private bounded allocation arena, no IRQ use. */
#define FF_WPA_HEAP_BYTES (128u*1024u)
void *ff_wpa_malloc(size_t);
void *ff_wpa_realloc(void *,size_t);
void ff_wpa_free(void *);
char *ff_wpa_strdup(const char *);
size_t ff_wpa_heap_used(void);
size_t ff_wpa_heap_high(void);
void ff_wpa_clock(uint32_t ms);
void ff_wpa_run_timers(void);
void ff_wpa_cancel_timers(void);
void ff_wpa_set_random(int (*)(void *,uint8_t *,size_t),void *);
void ff_wpa_crypto_poll(bool (*)(void *),void *);
bool ff_wpa_crypto_step(void);
