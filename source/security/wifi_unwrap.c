/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ff_wpa_build.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "includes.h"
#include "common.h"
#include "crypto/aes_wrap.h"
#include "wifi_auth.h"
#pragma GCC diagnostic pop
bool wifi_aes_unwrap(const uint8_t kek[16],
                     const uint8_t *in,
                     size_t n,
                     uint8_t *out,
                     size_t cap) {
  if (!out) {
    return false;
  }
  if (!kek || !in || n < 24 || n > 408 || n % 8 || cap < n - 8 || cap > 512) {
    if (cap <= 512) {
      forced_memzero(out, cap);
    }
    return false;
  }
  bool ok = aes_unwrap(kek, 16, (int)(n / 8 - 1), in, out) == 0;
  if (!ok) {
    forced_memzero(out, cap);
  }
  return ok;
}
