/* SPDX-License-Identifier: GPL-3.0-or-later
 * Exercise the actual pinned upstream supplicant, not a model replacement. */
#include "ff_wpa_build.h"
#include "includes.h"
#include "common.h"
#include "eloop.h"
#include "wifi_auth.h"
#include "ff_wpa_port.h"
#include "auth_vectors.h"
#include "key_vectors.h"
#include "group_vectors.h"
#include <assert.h>
#include <stdio.h>

static const uint8_t mac[6] = {2, 1, 2, 3, 4, 5}, ap[6] = {2, 6, 7, 8, 9, 10};
static bool zero(const void *p, size_t n) {
  const uint8_t *b = p;
  for (size_t i = 0; i < n; ++i) {
    if (b[i]) {
      return false;
    }
  }
  return true;
}

static void digest_eq(const uint8_t d[20], const char *hex) {
  for (unsigned i = 0; i < 20; ++i) {
    unsigned v;
    assert(sscanf(hex + 2 * i, "%2x", &v) == 1 && d[i] == v);
  }
}

static void crypto(void) {
  uint8_t key[80], out[48];
  memset(key, 0x0b, 20);
  assert(wifi_hmac_sha1(key, 20, (const uint8_t *)"Hi There", 8, out));
  digest_eq(out, "b617318655057264e28bc0b6fb378c8ef146be00"); /* RFC 2202 #1 */
  assert(wifi_hmac_sha1((const uint8_t *)"Jefe",
                        4,
                        (const uint8_t *)"what do ya want for nothing?",
                        28,
                        out));
  digest_eq(out, "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79"); /* #2 */
  memset(key, 0xaa, sizeof(key));
  const char *longkey =
      "Test Using Larger Than Block-Size Key - Hash Key First";
  assert(
      wifi_hmac_sha1(key, 80, (const uint8_t *)longkey, strlen(longkey), out));
  digest_eq(out, "aa4ae5e15272d00e95705637ce8a3b55ed402112"); /* #6 */
  assert(!wifi_hmac_sha1(NULL, 1, key, 1, out) && zero(out, 20));
  assert(!wifi_hmac_sha1(key, 129, key, 1, out) && zero(out, 20));
  assert(!wifi_hmac_sha1(key, 1, key, 1025, out) && zero(out, 20));
  assert(wifi_hmac_sha1(key, 1, NULL, 0, out));
  assert(wifi_ptk(vector_pmk, mac, ap, vector_snonce, vector_anonce, out));
  assert(!memcmp(out, vector_ptk, 48));
  assert(wifi_ptk(vector_pmk, ap, mac, vector_anonce, vector_snonce, out));
  assert(!memcmp(out, vector_ptk, 48));
  assert(wifi_equal(out, vector_ptk, 48));
  out[47] ^= 1;
  assert(!wifi_equal(out, vector_ptk, 48));
  wifi_secret_clear(out, 48);
  assert(zero(out, 48));
}

static void unwrap(void) {
  // RFC3394 4.1: independent standard known answer.
  const uint8_t kek[16] = {
      0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  uint8_t in[24] = {0x1f, 0xa6, 0x8b, 0x0a, 0x81, 0x12, 0xb4, 0x47,
                    0xae, 0xf3, 0x4b, 0xd8, 0xfb, 0x5a, 0x7b, 0x82,
                    0x9d, 0x3e, 0x86, 0x23, 0x71, 0xd2, 0xcf, 0xe5},
          out[408];
  assert(wifi_aes_unwrap(kek, in, 24, out, sizeof(out)));
  for (unsigned i = 0; i < 16; ++i) {
    assert(out[i] == i * 17);
  }
  in[0] ^= 1;
  assert(!wifi_aes_unwrap(kek, in, 24, out, sizeof(out)) &&
         zero(out, sizeof(out)));
  for (size_t n = 0; n < 24; ++n) {
    memset(out, 1, sizeof(out));
    assert(!wifi_aes_unwrap(kek, in, n, out, sizeof(out)) &&
           zero(out, sizeof(out)));
  }
  assert(!wifi_aes_unwrap(kek, in, 409, out, sizeof(out)));
  assert(!wifi_aes_unwrap(kek, in, 24, out, 15));
}

static int fixed(void *ctx, uint8_t *out, size_t n) {
  (void)ctx;
  assert(n == 32);
  memcpy(out, vector_snonce, n);
  return 0;
}

static void init(WifiAuth *a) {
  assert(!ff_wpa_heap_used());
  assert(wifi_auth_init(a, vector_pmk, vector_snonce));
  assert(wifi_auth_random_source(a, fixed, NULL));
  assert(wifi_auth_set_ap(a, key_ap_rsn, sizeof(key_ap_rsn), NULL, 0));
}

static void clear(WifiAuth *a) {
  wifi_auth_clear(a);
  assert(!ff_wpa_heap_used());
  const uint8_t *p = (const uint8_t *)&a->secret;
  for (size_t i = 0; i < sizeof(a->secret); ++i) {
    assert(!p[i]);
  }
}

static void receive(WifiAuth *a, const uint8_t *p, size_t n) {
  assert(!wifi_auth_receive(a, p, n, mac, ap));
}

static void m1(WifiAuth *a) {
  receive(a, vector_m1, sizeof(vector_m1));
  const WifiAuthAction *p = wifi_auth_action(a);
  assert(p && p->kind == WIFI_ACTION_TX && p->bytes == sizeof(vector_m2) &&
         !memcmp(p->data, vector_m2, p->bytes));
  assert(!wifi_auth_ready(a));
  wifi_auth_action_done(a);
}

static void complete(WifiAuth *a) {
  m1(a);
  receive(a, key_full_m3, sizeof(key_full_m3));
  const WifiAuthAction *p = wifi_auth_action(a);
  assert(p && p->kind == WIFI_ACTION_TX && p->bytes == sizeof(key_m4) &&
         !memcmp(p->data, key_m4, p->bytes));
  assert(!wifi_auth_ready(a));
  wifi_auth_action_done(a);
  p = wifi_auth_action(a);
  assert(p && p->kind == WIFI_ACTION_KEY && !p->group && p->bytes == 51 &&
         !memcmp(p->data + 12, vector_ptk + 32, 16));
  wifi_auth_action_done(a);
  p = wifi_auth_action(a);
  assert(p && p->kind == WIFI_ACTION_KEY && p->group && p->bytes == 51 &&
         !memcmp(p->data + 12, key_gtk, 16));
  assert(!memcmp(p->data + 4, key_rsc, 8));
  wifi_auth_action_done(a);
  assert(wifi_auth_ready(a));
}

static void drain_tx(WifiAuth *a) {
  while (wifi_auth_action(a)) {
    assert(wifi_auth_action(a)->kind == WIFI_ACTION_TX);
    wifi_auth_action_done(a);
  }
}

static void exchange(void) {
  WifiAuth a;
  init(&a);
  complete(&a);
  size_t stable = ff_wpa_heap_used();
  // Retransmitted M3 must not reinstall keys or reset packet counters.
  receive(&a, key_full_m3, sizeof(key_full_m3));
  drain_tx(&a);
  assert(a.queued_keys == 2);
  receive(&a, group_first, sizeof(group_first));
  const WifiAuthAction *p = wifi_auth_action(&a);
  assert(p && p->kind == WIFI_ACTION_KEY && p->group &&
         !memcmp(p->data + 12, group_gtk, 16));
  assert(!memcmp(p->data + 4, group_rsc, 8));
  wifi_auth_action_done(&a);
  p = wifi_auth_action(&a);
  assert(p && p->kind == WIFI_ACTION_TX && p->bytes == sizeof(group_reply) &&
         !memcmp(p->data, group_reply, p->bytes));
  wifi_auth_action_done(&a);
  assert(wifi_auth_ready(&a) && a.queued_keys == 3);
  receive(&a, group_first, sizeof(group_first));
  drain_tx(&a);
  assert(a.queued_keys == 3);
  receive(&a, group_retry, sizeof(group_retry));
  drain_tx(&a);
  assert(a.queued_keys == 3);
  assert(ff_wpa_heap_used() == stable);
  clear(&a);
}

static void rejected(void) {
  WifiAuth a;
  uint8_t b[513];
  for (unsigned kind = 0; kind < 4; ++kind) {
    init(&a);
    m1(&a);
    memcpy(b, key_full_m3, sizeof(key_full_m3));
    if (kind == 0) {
      b[81] ^= 1; /* MIC */
    }
    if (kind == 1) {
      b[16] = 0; /* Replay */
    }
    if (kind == 2) {
      b[99] ^= 1; /* Encrypted data / MIC */
    }
    if (kind == 3) {
      b[2] = 255; /* Claimed packet length */
    }
    receive(&a, b, sizeof(key_full_m3));
    assert(!a.queued_keys && !wifi_auth_action(&a) && !wifi_auth_ready(&a));
    receive(&a, key_full_m3, sizeof(key_full_m3));
    assert(a.queued_keys == 2);
    clear(&a);
  }
  init(&a);
  m1(&a);
  (void)wifi_auth_receive(
      &a, key_rsn_mismatch, sizeof(key_rsn_mismatch), mac, ap);
  assert(a.failed && !a.queued_keys);
  clear(&a);
  for (size_t n = 0; n < sizeof(key_full_m3); ++n) {
    init(&a);
    m1(&a);
    receive(&a, key_full_m3, n);
    assert(!a.queued_keys && !wifi_auth_ready(&a));
    clear(&a);
  }
  init(&a);
  receive(&a, b, sizeof(b));
  assert(!a.sm && a.dropped == 1);
  clear(&a);
  // Callback backpressure: do not process M3 until M2 is transmitted.
  init(&a);
  receive(&a, vector_m1, sizeof(vector_m1));
  receive(&a, key_full_m3, sizeof(key_full_m3));
  assert(a.rx_count == 1 && !a.queued_keys);
  wifi_auth_action_done(&a);
  assert(a.queued_keys == 2);
  clear(&a);
  init(&a);
  receive(&a, vector_m1, sizeof(vector_m1));
  for (unsigned i = 0; i < 4; ++i) {
    receive(&a, vector_m1, sizeof(vector_m1));
  }
  assert(wifi_auth_receive(&a, vector_m1, sizeof(vector_m1), mac, ap) ==
         WIFI_AUTH_STATE);
  assert(a.failed && !wifi_auth_ready(&a));
  clear(&a);
}

static unsigned fired;
static void timer(void *a, void *b) {
  (void)a;
  (void)b;
  ++fired;
}

static void platform(void) {
  void *blocks[256];
  unsigned n = 0;
  while (n < 256 && (blocks[n] = ff_wpa_malloc(1024))) {
    memset(blocks[n], 0xa5, 1024);
    ++n;
  }
  assert(n > 100 && n < 128 && !ff_wpa_malloc(FF_WPA_HEAP_BYTES));
  for (unsigned i = 0; i < n; i += 2) {
    ff_wpa_free(blocks[i]);
  }
  for (unsigned i = 1; i < n; i += 2) {
    ff_wpa_free(blocks[i]);
  }
  assert(!ff_wpa_heap_used());
  void *p = ff_wpa_malloc(120000);
  assert(p);
  ff_wpa_free(p);
  ff_wpa_clock(UINT32_MAX - 5);
  assert(!eloop_register_timeout(0, 10000, timer, NULL, NULL));
  ff_wpa_clock(3);
  ff_wpa_run_timers();
  assert(!fired);
  ff_wpa_clock(4);
  ff_wpa_run_timers();
  assert(fired == 1);
  for (unsigned i = 0; i < 16; ++i) {
    assert(!eloop_register_timeout(1, 0, timer, NULL, NULL));
  }
  assert(eloop_register_timeout(1, 0, timer, NULL, NULL) == -1);
  assert(eloop_cancel_timeout(timer, NULL, NULL) == 16);
  ff_wpa_clock(2000);
  ff_wpa_run_timers();
  assert(fired == 1);
  uint8_t bytes[32];
  ff_wpa_set_random(NULL, NULL);
  assert(os_get_random(bytes, sizeof(bytes)) == -1);
  WifiAuth a;
  assert(wifi_auth_init(&a, vector_pmk, vector_snonce));
  assert(wifi_auth_set_ap(&a, key_ap_rsn, sizeof(key_ap_rsn), NULL, 0));
  receive(&a, vector_m1, sizeof(vector_m1));
  assert(a.rng && a.seed_used && wifi_auth_action(&a));
  assert(memcmp(wifi_auth_action(&a)->data + 17, vector_snonce, 32));
  clear(&a);
}

static void fuzz(void) {
  WifiAuth a;
  uint32_t seed = 27;
  uint8_t p[1025];
  for (unsigned i = 0; i < 20000; ++i) {
    init(&a);
    if (i & 1) {
      m1(&a);
    }
    seed = seed * 1664525 + 1013904223;
    size_t n = seed % sizeof(p);
    for (size_t j = 0; j < n; ++j) {
      seed = seed * 1664525 + 1013904223;
      p[j] = (uint8_t)(seed >> 24);
    }
    (void)wifi_auth_receive(&a, p, n, mac, ap);
    assert(!a.queued_keys);
    clear(&a);
  }
}

int main(void) {
  crypto();
  unwrap();
  exchange();
  rejected();
  platform();
  fuzz();
  puts(
      "Upstream WPA: independent four-way/group vectors, no key reinstall, "
      "invalid MIC/replay/truncation, bounded queues/heap/timers/RNG, 20000 "
      "fuzz inputs passed");
}
