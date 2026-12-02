/* SPDX-License-Identifier: GPL-3.0-only */
#include "ff_wpa_build.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "includes.h"
#include "common.h"
#include "eloop.h"
#include "ff_wpa_port.h"
#include "ftp_memory.h"
#include <stdalign.h>
#pragma GCC diagnostic pop
// Headers and blocks are aligned to max_align_t. Fixed arena, first-fit split
// and coalesce. Zero on free; invalid/double frees are a programming fault.
typedef union {
  max_align_t align;
  struct {
    size_t size;
    bool used;
  } h;
} Block;

static FTP_WORK alignas(max_align_t) uint8_t arena[FF_WPA_HEAP_BYTES];
static bool initialized;
static size_t used;
static size_t high;
static uint64_t milliseconds;
static uint32_t previous;
static int (*random_fn)(void *, uint8_t *, size_t);
static void *random_ctx;
static bool (*crypto_poll)(void *);
static void *crypto_ctx;
static unsigned crypto_calls;
void *ff_wpa_malloc(size_t n) {
  if (!n || n > sizeof(arena) - sizeof(Block)) {
    return NULL;
  }
  if (!initialized) {
    ((Block *)arena)->h.size = sizeof(arena) - sizeof(Block);
    initialized = true;
  }
  n = (n + sizeof(Block) - 1) / sizeof(Block) * sizeof(Block);
  for (size_t off = 0; off < sizeof(arena);) {
    Block *b = (Block *)(arena + off);
    if (!b->h.used && b->h.size >= n) {
      if (b->h.size >= n + 2 * sizeof(Block)) {
        Block *tail = (Block *)((uint8_t *)(b + 1) + n);
        tail->h.size = b->h.size - n - sizeof(Block);
        tail->h.used = false;
        b->h.size = n;
      }
      b->h.used = true;
      used += b->h.size;
      if (used > high) {
        high = used;
      }
      return b + 1;
    }
    off += sizeof(Block) + b->h.size;
  }
  return NULL;
}

void ff_wpa_free(void *p) {
  if (!p) {
    return;
  }
  Block *found = NULL;
  for (size_t off = 0; initialized && off < sizeof(arena);) {
    Block *b = (Block *)(arena + off);
    if (b + 1 == p) {
      found = b;
      break;
    }
    off += sizeof(Block) + b->h.size;
  }
  if (!found || !found->h.used) {
    abort();
  }
  volatile uint8_t *wipe = p;
  for (size_t i = 0; i < found->h.size; ++i) {
    wipe[i] = 0;
  }
  used -= found->h.size;
  found->h.used = false;
  for (size_t off = 0; off < sizeof(arena);) {
    Block *b = (Block *)(arena + off);
    size_t next = off + sizeof(Block) + b->h.size;
    if (next < sizeof(arena)) {
      Block *t = (Block *)(arena + next);
      if (!b->h.used && !t->h.used) {
        b->h.size += sizeof(Block) + t->h.size;
        continue;
      }
    }
    off = next;
  }
}

void *ff_wpa_realloc(void *p, size_t n) {
  if (!p) {
    return ff_wpa_malloc(n);
  }
  if (!n) {
    ff_wpa_free(p);
    return NULL;
  }
  Block *b = (Block *)p - 1;
  void *q = ff_wpa_malloc(n);
  if (!q) {
    return NULL;
  }
  memcpy(q, p, n < b->h.size ? n : b->h.size);
  ff_wpa_free(p);
  return q;
}

char *ff_wpa_strdup(const char *s) {
  size_t n = strlen(s) + 1;
  char *p = ff_wpa_malloc(n);
  if (p) {
    memcpy(p, s, n);
  }
  return p;
}

void *os_zalloc(size_t n) {
  void *p = ff_wpa_malloc(n);
  if (p) {
    memset(p, 0, n);
  }
  return p;
}

size_t ff_wpa_heap_used(void) {
  return used;
}

size_t ff_wpa_heap_high(void) {
  return high;
}

void ff_wpa_clock(uint32_t ms) {
  milliseconds += (uint32_t)(ms - previous);
  previous = ms;
}

int os_get_reltime(struct os_reltime *t) {
  t->sec = (os_time_t)(milliseconds / 1000);
  t->usec = (os_time_t)(milliseconds % 1000) * 1000;
  return 0;
}

int os_get_time(struct os_time *t) {
  t->sec = (os_time_t)(milliseconds / 1000);
  t->usec = (os_time_t)(milliseconds % 1000) * 1000;
  return 0;
}

void ff_wpa_set_random(int (*fn)(void *, uint8_t *, size_t), void *ctx) {
  random_fn = fn;
  random_ctx = ctx;
}

int os_get_random(unsigned char *out, size_t n) {
  return random_fn ? random_fn(random_ctx, out, n) : -1;
}

void ff_wpa_crypto_poll(bool (*fn)(void *), void *ctx) {
  crypto_poll = fn;
  crypto_ctx = ctx;
  crypto_calls = 0;
}

bool ff_wpa_crypto_step(void) {
  return !crypto_poll || (++crypto_calls % 32) || crypto_poll(crypto_ctx);
}

#define TIMER_MAX 16
static struct Timer {
  bool active;
  uint64_t when;
  eloop_timeout_handler fn;
  void *a, *b;
} timers[TIMER_MAX];
int eloop_register_timeout(
    unsigned sec, unsigned usec, eloop_timeout_handler fn, void *a, void *b) {
  for (unsigned i = 0; i < TIMER_MAX; ++i) {
    if (!timers[i].active) {
      timers[i] = (struct Timer){
          true, milliseconds * 1000 + (uint64_t)sec * 1000000 + usec, fn, a, b};
      return 0;
    }
  }
  return -1;
}

int eloop_cancel_timeout(eloop_timeout_handler fn, void *a, void *b) {
  int n = 0;
  for (unsigned i = 0; i < TIMER_MAX; ++i) {
    if (timers[i].active && timers[i].fn == fn &&
        (a == ELOOP_ALL_CTX || a == timers[i].a) &&
        (b == ELOOP_ALL_CTX || b == timers[i].b)) {
      timers[i].active = false;
      ++n;
    }
  }
  return n;
}

int eloop_is_timeout_registered(eloop_timeout_handler fn, void *a, void *b) {
  for (unsigned i = 0; i < TIMER_MAX; ++i) {
    if (timers[i].active && timers[i].fn == fn && timers[i].a == a &&
        timers[i].b == b) {
      return 1;
    }
  }
  return 0;
}

void ff_wpa_run_timers(bool (*can_dispatch)(void *), void *ctx) {
  // Bounded pass: at most TIMER_MAX callbacks; no recursive dispatch.
  for (unsigned i = 0; i < TIMER_MAX; ++i) {
    if (timers[i].active && timers[i].when <= milliseconds * 1000) {
      if (can_dispatch && !can_dispatch(ctx)) {
        return;
      }
      struct Timer t = timers[i];
      timers[i].active = false;
      t.fn(t.a, t.b);
    }
  }
}

void ff_wpa_cancel_timers(void) {
  memset(timers, 0, sizeof(timers));
}
