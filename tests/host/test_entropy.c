/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_entropy.h"
#include "mbedtls/ctr_drbg.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
  unsigned reads;
  unsigned polls;
  unsigned fail_at;
  unsigned cancel_at;
  unsigned stuck_lane;
  uint32_t now;
  uint32_t step;
  uint32_t salt;
  uint32_t last_delay;
} Fake;

static bool read_word(void *ctx, unsigned lane, uint32_t *out) {
  Fake *f = ctx;
  assert(lane == (f->reads & 1));
  ++f->reads;
  *out = f->salt + 0xabc123u + f->reads * 0x12345u;
  if (f->stuck_lane == lane + 1) {
    *out = 0;
  }
  f->now += f->step;
  if (f->reads == 64) {
    f->now += f->last_delay;
  }
  return f->reads != f->fail_at;
}

static uint32_t ticks(void *ctx) {
  return ((Fake *)ctx)->now;
}

static bool cancel(void *ctx) {
  Fake *f = ctx;
  ++f->polls;
  return f->cancel_at && f->polls >= f->cancel_at;
}

static bool zero(const uint8_t *p) {
  for (unsigned i = 0; i < 32; ++i) {
    if (p[i]) {
      return false;
    }
  }
  return true;
}

int main(void) {
  // Unmodified upstream known-answer vectors, AES-128, prediction resistance
  // on/off and explicit nonce. No hardware-entropy claim from these tests.
  assert(!mbedtls_ctr_drbg_self_test(1));
  Fake f = {.now = UINT32_MAX - 20, .step = 1};
  WifiEntropyIo io = {&f, read_word, ticks, cancel, 1};
  WifiEntropyResult r;
  uint8_t out[32], first[32];
  assert(!wifi_entropy_nonce(&io, out, &r) && r.generated && r.words == 64 &&
         r.elapsed_ticks == 64 && !zero(out));
  memcpy(first, out, 32);
  f = (Fake){0};
  assert(!wifi_entropy_nonce(&io, out, &r) && !memcmp(first, out, 32));
  f = (Fake){.salt = 1};
  assert(!wifi_entropy_nonce(&io, out, &r) && memcmp(first, out, 32));
  for (unsigned lane = 1; lane <= 2; ++lane) {
    f = (Fake){.stuck_lane = lane};
    assert(wifi_entropy_nonce(&io, out, &r) == WIFI_ENTROPY_STUCK);
    assert(!r.generated && zero(out) && f.reads == lane + 2);
  }
  for (unsigned i = 1; i <= 64; ++i) {
    f = (Fake){.fail_at = i};
    assert(wifi_entropy_nonce(&io, out, &r) == WIFI_ENTROPY_IO);
    assert(zero(out) && !r.generated && r.words == i - 1);
  }
  for (unsigned i = 1; i <= 65; ++i) {
    f = (Fake){.cancel_at = i};
    assert(wifi_entropy_nonce(&io, out, &r) == WIFI_ENTROPY_CANCELLED);
    assert(zero(out) && !r.generated && r.words == i - 1);
  }
  f = (Fake){.step = 1000};
  assert(wifi_entropy_nonce(&io, out, &r) == WIFI_ENTROPY_TIMEOUT &&
         r.words == 2 && zero(out));
  f = (Fake){.step = 32};
  assert(wifi_entropy_nonce(&io, out, &r) == WIFI_ENTROPY_TIMEOUT &&
         r.words == 63 && zero(out));
  // Timeout after final read/DRBG must still erase a generated nonce.
  f = (Fake){.last_delay = 2000};
  assert(wifi_entropy_nonce(&io, out, &r) == WIFI_ENTROPY_TIMEOUT &&
         r.words == 64 && zero(out));
  io.ticks_per_ms = UINT32_MAX;
  assert(wifi_entropy_nonce(&io, out, &r) == WIFI_ENTROPY_ARGUMENT &&
         zero(out));
  assert(wifi_entropy_nonce(NULL, out, &r) == WIFI_ENTROPY_ARGUMENT &&
         zero(out));
  puts(
      "Device entropy: CTR_DRBG KATs, bounds, lanes, stuck/IO/cancel/deadline "
      "failures and erasure passed");
}
