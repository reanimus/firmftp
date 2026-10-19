/* SPDX-License-Identifier: GPL-3.0-or-later
 * Compatibility adapters: all cryptographic constructions are upstream. */
#include "ff_wpa_build.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "includes.h"
#include "common.h"
#include "crypto/sha1.h"
#include "common/wpa_common.h"
#include "wifi_auth.h"
#pragma GCC diagnostic pop
void wifi_secret_clear(void *p, size_t n) {
  forced_memzero(p, n);
}

void mbedtls_platform_zeroize(void *p, size_t n) {
  forced_memzero(p, n);
}

bool wifi_equal(const void *a, const void *b, size_t n) {
  return os_memcmp_const(a, b, n) == 0;
}

bool wifi_hmac_sha1(const uint8_t *key,
                    size_t kn,
                    const uint8_t *p,
                    size_t n,
                    uint8_t out[20]) {
  if (!out) {
    return false;
  }
  if (!key || !kn || kn > 128 || (!p && n) || n > 1024) {
    forced_memzero(out, 20);
    return false;
  }
  bool ok = hmac_sha1(key, kn, p, n, out) == 0;
  if (!ok) {
    forced_memzero(out, 20);
  }
  return ok;
}

bool wifi_ptk(const uint8_t pmk[32],
              const uint8_t mac[6],
              const uint8_t ap[6],
              const uint8_t snonce[32],
              const uint8_t anonce[32],
              uint8_t out[48]) {
  if (!pmk || !mac || !ap || !snonce || !anonce || !out) {
    return false;
  }
  struct wpa_ptk ptk = {0};
  bool ok = wpa_pmk_to_ptk(pmk,
                           32,
                           "Pairwise key expansion",
                           mac,
                           ap,
                           snonce,
                           anonce,
                           &ptk,
                           WPA_KEY_MGMT_PSK,
                           WPA_CIPHER_CCMP,
                           NULL,
                           0,
                           0,
                           0) == 0;
  if (ok) {
    memcpy(out, ptk.kck, 16);
    memcpy(out + 16, ptk.kek, 16);
    memcpy(out + 32, ptk.tk, 16);
  } else {
    forced_memzero(out, 48);
  }
  forced_memzero(&ptk, sizeof(ptk));
  return ok;
}
