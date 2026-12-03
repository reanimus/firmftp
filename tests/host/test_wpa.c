/* SPDX-License-Identifier: GPL-3.0-only
 * Exercise the actual pinned upstream supplicant, not a model replacement. */
#include "ff_wpa_build.h"
#include "includes.h"
#include "common.h"
#include "eloop.h"
#include "rsn_supp/wpa.h"
#include "rsn_supp/wpa_i.h"
#include "wifi_auth.h"
#include "ff_wpa_port.h"
#include "crypto/crypto.h"
#include "crypto_platform.h"
#include "psa/crypto.h"
#include "psa/crypto_extra.h"
#include "digest.h"
#include "auth_vectors.h"
#include "key_vectors.h"
#include "group_vectors.h"
#include "legacy_vectors.h"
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

static int unexpected_wep_random(void *ctx, uint8_t *out, size_t n) {
  unsigned *calls = ctx;
  ++*calls;
  memset(out, 0xa7, n);
  return -1;
}

static int fixed(void *ctx, uint8_t *out, size_t n) {
  (void)ctx;
  assert(n == 32);
  memcpy(out, vector_snonce, n);
  return 0;
}

static void init(WifiAuth *a) {
  assert(!ff_wpa_heap_used());
  assert(wifi_auth_init(a, vector_pmk));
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

static void queue_timer_action(void *ctx, void *unused) {
  (void)unused;
  WifiAuth *auth = ctx;
  struct wpa_sm *sm = auth->sm;
  const uint8_t packet[] = {2, 1, 0, 0};
  assert(sm->ctx->ether_send(auth, ap, 0x888e, packet, sizeof(packet)) == 0);
}

static void timer_action_order(void) {
  WifiAuth auth;
  init(&auth);
  complete(&auth);
  wifi_auth_tick(&auth, 100);
  unsigned before = fired;
  assert(!eloop_register_timeout(0, 0, queue_timer_action, &auth, NULL));
  assert(!eloop_register_timeout(0, 0, timer, NULL, NULL));
  wifi_auth_tick(&auth, 101);
  assert(wifi_auth_action(&auth) && fired == before);
  WifiAuthAction pending = *wifi_auth_action(&auth);
  wifi_auth_tick(&auth, 102);
  assert(fired == before &&
         !memcmp(wifi_auth_action(&auth), &pending, sizeof(pending)));
  wifi_auth_action_done(&auth);
  wifi_auth_tick(&auth, 103);
  assert(fired == before + 1 && wifi_auth_ready(&auth));
  clear(&auth);
}

// Call the registered production driver callback, without replacing upstream.
static void key_callback_validation(void) {
  for (unsigned invalid = 0; invalid < 13; ++invalid) {
    WifiAuth auth;
    init(&auth);
    complete(&auth);
    struct wpa_sm *sm = auth.sm;
    uint8_t key[32] = {0}, sequence[9] = {0};
    int link = -1, index = 0;
    enum wpa_alg algorithm = WPA_ALG_CCMP;
    enum key_flag flags = KEY_FLAG_PAIRWISE_RX_TX;
    const uint8_t *address = ap, *bytes = key, *counter = sequence;
    size_t length = 16, counter_length = 8;
    switch (invalid) {
      case 0:
        link = 0;
        break;
      case 1:
        algorithm = WPA_ALG_TKIP;
        break;
      case 2:
        length = 15;
        break;
      case 3:
        length = 17;
        break;
      case 4:
        bytes = NULL;
        break;
      case 5:
        counter_length = 9;
        break;
      case 6:
        counter = NULL;
        break;
      case 7:
        index = -1;
        break;
      case 8:
        index = 4;
        break;
      case 9:
        index = 1;
        break;
      case 10:
        address = mac;
        break;
      case 11:
        flags = KEY_FLAG_GROUP | KEY_FLAG_TX;
        break;
      case 12:
        address = NULL;
        break;
    }
    assert(sm->ctx->set_key(&auth,
                            link,
                            algorithm,
                            address,
                            index,
                            1,
                            counter,
                            counter_length,
                            bytes,
                            length,
                            flags) == -1);
    assert(auth.failed && !wifi_auth_ready(&auth) && !wifi_auth_action(&auth));
    assert(auth.queued_keys == 2);
    clear(&auth);
  }
  WifiAuth auth;
  init(&auth);
  complete(&auth);
  struct wpa_sm *sm = auth.sm;
  // Optional receive-only PTK preinstallation is unsupported, not fatal.
  assert(sm->ctx->set_key(&auth,
                          -1,
                          WPA_ALG_CCMP,
                          ap,
                          0,
                          0,
                          NULL,
                          0,
                          vector_ptk + 32,
                          16,
                          KEY_FLAG_PAIRWISE_NEXT) == -1);
  assert(wifi_auth_ready(&auth) && !wifi_auth_action(&auth));
  // All four GTK slots are representable; callback acceptance copies key/RSC
  // bytes and action completion erases the owned copy.
  for (int index = 0; index < 4; ++index) {
    uint8_t key[16], sequence[8];
    memset(key, 0xa5, sizeof(key));
    memset(sequence, 0x5a, sizeof(sequence));
    assert(sm->ctx->set_key(&auth,
                            -1,
                            WPA_ALG_CCMP,
                            NULL,
                            index,
                            0,
                            sequence,
                            sizeof(sequence),
                            key,
                            sizeof(key),
                            KEY_FLAG_GROUP_RX) == 0);
    const WifiAuthAction *action = wifi_auth_action(&auth);
    assert(action && action->group && action->bytes == 51);
    assert(action->data[0] == index && action->data[1] == 4);
    assert(!memcmp(action->data + 4, sequence, sizeof(sequence)));
    assert(!memcmp(action->data + 12, key, sizeof(key)));
    memset(key, 0, sizeof(key));
    memset(sequence, 0, sizeof(sequence));
    assert(action->data[4] == 0x5a && action->data[12] == 0xa5);
    wifi_auth_action_done(&auth);
    assert(zero(action, sizeof(*action)) && wifi_auth_ready(&auth));
  }
  clear(&auth);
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
  ff_wpa_run_timers(NULL, NULL);
  assert(!fired);
  ff_wpa_clock(4);
  ff_wpa_run_timers(NULL, NULL);
  assert(fired == 1);
  for (unsigned i = 0; i < 16; ++i) {
    assert(!eloop_register_timeout(1, 0, timer, NULL, NULL));
  }
  assert(eloop_register_timeout(1, 0, timer, NULL, NULL) == -1);
  assert(eloop_cancel_timeout(timer, NULL, NULL) == 16);
  ff_wpa_clock(2000);
  ff_wpa_run_timers(NULL, NULL);
  assert(fired == 1);
  uint8_t bytes[32];
  ff_wpa_set_random(NULL, NULL);
  assert(os_get_random(bytes, sizeof(bytes)) == -1);
  WifiAuth a;
  assert(wifi_auth_init(&a, vector_pmk));
  assert(wifi_auth_set_ap(&a, key_ap_rsn, sizeof(key_ap_rsn), NULL, 0));
  receive(&a, vector_m1, sizeof(vector_m1));
  assert(a.random && wifi_auth_action(&a));
  assert(memcmp(wifi_auth_action(&a)->data + 17, vector_snonce, 32));
  uint8_t first_nonce[32];
  memcpy(first_nonce, wifi_auth_action(&a)->data + 17, sizeof(first_nonce));
  // Exercise the real library's reseed boundary. A busy/unavailable native
  // source must surface as failure with no partial random output.
  test_crypto_entropy_failure = true;
  bool failed = false;
  for (unsigned i = 0; i <= MBEDTLS_PSA_RNG_RESEED_INTERVAL + 1; ++i) {
    memset(bytes, 0xa5, sizeof(bytes));
    if (a.random(a.random_ctx, bytes, sizeof(bytes))) {
      assert(zero(bytes, sizeof(bytes)));
      failed = true;
      break;
    }
  }
  assert(failed);
  test_crypto_entropy_failure = false;
  assert(!a.random(a.random_ctx, bytes, sizeof(bytes)));
  size_t entropy_calls = test_crypto_entropy_calls;
  clear(&a);
  assert(wifi_auth_init(&a, vector_pmk));
  assert(wifi_auth_set_ap(&a, key_ap_rsn, sizeof(key_ap_rsn), NULL, 0));
  receive(&a, vector_m1, sizeof(vector_m1));
  assert(wifi_auth_action(&a));
  assert(memcmp(
      first_nonce, wifi_auth_action(&a)->data + 17, sizeof(first_nonce)));
  assert(test_crypto_entropy_calls == entropy_calls);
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

typedef struct {
  WifiSecurity security;
  const uint8_t *ie, *m1, *m2, *m3, *m4, *group, *group_reply, *rekey,
      *rekey_reply, *gtk, *newgtk;
  size_t ie_n, m1_n, m2_n, m3_n, m4_n, group_n, group_reply_n, rekey_n,
      rekey_reply_n, key_n;
} LegacyVector;
#define LEGACY_VECTOR(name, mode, bytes) \
  {mode,                                 \
   name##_ie,                            \
   name##_m1,                            \
   name##_m2,                            \
   name##_m3,                            \
   name##_m4,                            \
   name##_group,                         \
   name##_group_reply,                   \
   name##_rekey,                         \
   name##_rekey_reply,                   \
   name##_gtk,                           \
   name##_newgtk,                        \
   sizeof(name##_ie),                    \
   sizeof(name##_m1),                    \
   sizeof(name##_m2),                    \
   sizeof(name##_m3),                    \
   sizeof(name##_m4),                    \
   sizeof(name##_group),                 \
   sizeof(name##_group_reply),           \
   sizeof(name##_rekey),                 \
   sizeof(name##_rekey_reply),           \
   bytes}

static void legacy_init(WifiAuth *auth, const LegacyVector *v) {
  assert(wifi_auth_init(auth, vector_pmk));
  assert(wifi_auth_security(auth, v->security));
  assert(wifi_auth_random_source(auth, fixed, NULL));
  assert(wifi_auth_set_ap(auth, v->ie, v->ie_n, NULL, 0));
}
static void expect_tx(WifiAuth *auth, const uint8_t *expected, size_t size) {
  const WifiAuthAction *action = wifi_auth_action(auth);
  assert(action && action->kind == WIFI_ACTION_TX && action->bytes == size);
  assert(!memcmp(action->data, expected, size));
  wifi_auth_action_done(auth);
}
static void expect_key(WifiAuth *auth,
                       const LegacyVector *v,
                       bool group,
                       unsigned index,
                       const uint8_t *key) {
  const WifiAuthAction *action = wifi_auth_action(auth);
  assert(action && action->kind == WIFI_ACTION_KEY && action->group == group);
  assert(action->bytes == 51 && action->data[0] == index &&
         action->data[1] == (v->key_n == 32 ? 3 : 4));
  assert(action->data[2] == group && action->data[3] == v->key_n &&
         action->data[44] == 3);
  assert(!memcmp(action->data + 12, key, 16));
  if (v->key_n == 32) {
    // Vectors retain authenticator order: TK, AP Tx MIC, AP Rx MIC.
    // Calico stores this order directly in WpaKey (main/tx/rx), then its
    // driver sends main/rx/tx. In station terms the command is TK/Tx/Rx.
    // Upstream wpa_supplicant already performs that conversion for us.
    assert(
        memcmp(key + 16, key + 24, 8));  // Detect reversal with distinct keys.
    assert(!memcmp(action->data + 28, key + 24, 8));  // Station Tx = AP Rx.
    assert(!memcmp(action->data + 36, key + 16, 8));  // Station Rx = AP Tx.
  }
  wifi_auth_action_done(auth);
}
static void legacy_complete(WifiAuth *auth, const LegacyVector *v) {
  receive(auth, v->m1, v->m1_n);
  expect_tx(auth, v->m2, v->m2_n);
  receive(auth, v->m3, v->m3_n);
  expect_tx(auth, v->m4, v->m4_n);
  expect_key(auth, v, false, 0, legacy_ptk + 32);
  if (wifi_security_wpa1(v->security)) {
    assert(!wifi_auth_ready(auth));  // WPA1 GTK arrives in a separate exchange.
    receive(auth, v->group, v->group_n);
    expect_key(auth, v, true, 1, v->gtk);
    expect_tx(auth, v->group_reply, v->group_reply_n);
  } else {
    expect_key(auth, v, true, 1, v->gtk);
  }
  assert(wifi_auth_ready(auth));
  assert(auth->result.m2_submitted == 1 && auth->result.m4_submitted == 1);
}
static void legacy_modes(void) {
  const LegacyVector cases[] = {
      LEGACY_VECTOR(wpa_tkip, WIFI_SECURITY_WPA_TKIP, 32),
      LEGACY_VECTOR(wpa_aes, WIFI_SECURITY_WPA_AES, 16),
      LEGACY_VECTOR(rsn_tkip, WIFI_SECURITY_WPA2_TKIP, 32)};
  for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    const LegacyVector *v = &cases[i];
    WifiAuth auth;
    legacy_init(&auth, v);
    legacy_complete(&auth, v);
    receive(&auth, v->m3, v->m3_n);
    drain_tx(&auth);
    assert(auth.queued_keys == 2);
    receive(&auth, v->rekey, v->rekey_n);
    expect_key(&auth, v, true, 2, v->newgtk);
    expect_tx(&auth, v->rekey_reply, v->rekey_reply_n);
    assert(wifi_auth_ready(&auth) && auth.queued_keys == 3);
    receive(&auth, v->rekey, v->rekey_n);
    drain_tx(&auth);
    assert(auth.queued_keys == 3);
    if (wifi_security_tkip(v->security)) {
      wifi_auth_mic_failure(&auth, true);
      const WifiAuthAction *report = wifi_auth_action(&auth);
      assert(report && report->kind == WIFI_ACTION_TX && report->bytes >= 99);
      assert((report->data[5] & 0x0c) == 0x0c);  // ERROR and REQUEST bits.
      wifi_auth_action_done(&auth);
    }
    clear(&auth);
    for (unsigned bad = 0; bad < 3; ++bad) {
      legacy_init(&auth, v);
      receive(&auth, v->m1, v->m1_n);
      expect_tx(&auth, v->m2, v->m2_n);
      uint8_t invalid[512];
      memcpy(invalid, v->m3, v->m3_n);
      if (bad == 0) {
        invalid[81] ^= 1;
      }
      if (bad == 1) {
        invalid[16] = 0;
      }
      receive(&auth, invalid, v->m3_n - (bad == 2));
      assert(!auth.queued_keys && !wifi_auth_ready(&auth));
      clear(&auth);
    }
  }
  for (unsigned size = 5; size <= 16; ++size) {
    for (unsigned index = 0; index <= 4; ++index) {
      WifiAuth auth;
      uint8_t key[16];
      memset(key, 0xa5, sizeof(key));
      assert(wifi_auth_init(&auth, vector_pmk));
      assert(wifi_auth_security(&auth, WIFI_SECURITY_WEP));
      bool valid = (size == 5 || size == 13 || size == 16) && index < 4;
      assert(wifi_auth_wep_key(&auth, key, size, index) == valid);
      if (valid) {
        assert(auth.action_count == 1 && auth.queued_keys == 1);
        const WifiAuthAction *action = wifi_auth_action(&auth);
        assert(action && action->kind == WIFI_ACTION_KEY &&
               action->bytes == 51);
        assert(action->data[0] == index && action->data[1] == 2 &&
               action->data[2] == 3 && action->data[3] == size);
        assert(!memcmp(action->data + 12, key, size));
        assert(action->data[44] == 3 && zero(action->data + 4, 8));
        assert(zero(action->data + 12 + size, 32 - size));
        assert(zero(action->data + 45, 6));
        assert(!wifi_auth_ready(&auth) && !auth.result.keys_ready);
        assert(!wifi_auth_wep_key(
            &auth, key, size, index));  // No duplicate enqueue.
        wifi_auth_action_done(&auth);
        assert(!wifi_auth_action(&auth) && wifi_auth_ready(&auth));
        assert(auth.result.keys_ready && !auth.result.group_keys_submitted);
        assert(zero(auth.actions, sizeof(auth.actions)));
        assert(!wifi_auth_wep_key(&auth, key, size, index));
      }
      clear(&auth);
    }
  }
  // Static WEP installation must not generate or install unrelated keys.
  WifiAuth auth;
  unsigned calls = 0;
  assert(wifi_auth_init(&auth, vector_pmk));
  assert(wifi_auth_security(&auth, WIFI_SECURITY_WEP));
  assert(wifi_auth_random_source(&auth, unexpected_wep_random, &calls));
  assert(wifi_auth_wep_key(&auth, vector_pmk, 13, 0));
  assert(!calls && !auth.failed && !auth.result.error);
  assert(auth.action_count == 1 && auth.queued_keys == 1);
  wifi_auth_action_done(&auth);
  assert(wifi_auth_ready(&auth));
  clear(&auth);
}

static void psa_resources(void) {
  // A failed first initialization must erase hash output and allow a later
  // clean retry. The fake source is only linked into host executables.
  mbedtls_psa_crypto_free();
  test_crypto_entropy_failure = true;
  uint8_t output[32];
  memset(output, 0xa5, sizeof(output));
  assert(!sha256_hash("abc", 3, output) && zero(output, sizeof(output)));
  test_crypto_entropy_failure = false;
  assert(sha256_hash("abc", 3, output));
  size_t entropy_calls = test_crypto_entropy_calls;
  assert(psa_crypto_init() == PSA_SUCCESS);
  assert(test_crypto_entropy_calls == entropy_calls);

  // FIPS 197 AES-128 vector; both directions support the supplicant's in-place
  // block interface even though the PSA backend requires disjoint buffers.
  const uint8_t key[16] = {
      0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  const uint8_t plaintext[16] = {0x00,
                                 0x11,
                                 0x22,
                                 0x33,
                                 0x44,
                                 0x55,
                                 0x66,
                                 0x77,
                                 0x88,
                                 0x99,
                                 0xaa,
                                 0xbb,
                                 0xcc,
                                 0xdd,
                                 0xee,
                                 0xff};
  const uint8_t ciphertext[16] = {0x69,
                                  0xc4,
                                  0xe0,
                                  0xd8,
                                  0x6a,
                                  0x7b,
                                  0x04,
                                  0x30,
                                  0xd8,
                                  0xcd,
                                  0xb7,
                                  0x80,
                                  0x70,
                                  0xb4,
                                  0xc5,
                                  0x5a};
  assert(!aes_encrypt_init(key, 15));
  for (unsigned round = 0; round < 100; ++round) {
    void *contexts[MBEDTLS_PSA_KEY_SLOT_COUNT];
    for (unsigned slot = 0; slot < MBEDTLS_PSA_KEY_SLOT_COUNT; ++slot) {
      contexts[slot] = aes_encrypt_init(key, sizeof(key));
      assert(contexts[slot]);
    }
    size_t used = ff_wpa_heap_used();
    assert(!aes_encrypt_init(key, sizeof(key)));
    assert(ff_wpa_heap_used() == used);
    memcpy(output, plaintext, 16);
    assert(!aes_encrypt(contexts[0], output, output));
    assert(!memcmp(output, ciphertext, 16));
    for (unsigned slot = 0; slot < MBEDTLS_PSA_KEY_SLOT_COUNT; ++slot) {
      aes_encrypt_deinit(contexts[slot]);
    }
    void *decrypt = aes_decrypt_init(key, sizeof(key));
    assert(decrypt && !aes_decrypt(decrypt, output, output));
    assert(!memcmp(output, plaintext, 16));
    aes_decrypt_deinit(decrypt);
    assert(!ff_wpa_heap_used());
  }
  mbedtls_psa_crypto_free();
}

int main(void) {
  psa_resources();
  legacy_modes();
  crypto();
  unwrap();
  exchange();
  rejected();
  platform();
  key_callback_validation();
  timer_action_order();
  fuzz();
  puts(
      "Upstream WPA: independent four-way/group vectors, no key reinstall, "
      "invalid MIC/replay/truncation, bounded queues/heap/timers/RNG, 20000 "
      "fuzz inputs passed");
}
