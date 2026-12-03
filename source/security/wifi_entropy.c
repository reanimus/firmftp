/* SPDX-License-Identifier: GPL-3.0-only */
#include "wifi_entropy.h"
#include "crypto_entropy.h"
#include "digest.h"
#include "mbedtls/platform_util.h"
#include <string.h>

WifiEntropyError wifi_entropy_nonce(const WifiEntropyIo *entropy_io,
                                    uint8_t out[32],
                                    WifiEntropyResult *entropy_result) {
  if (out) {
    mbedtls_platform_zeroize(out, 32);
  }
  if (!entropy_result) {
    return WIFI_ENTROPY_ARGUMENT;
  }
  memset(entropy_result, 0, sizeof(*entropy_result));
  if (!out) {
    return entropy_result->error = WIFI_ENTROPY_ARGUMENT;
  }
  uint32_t start =
      entropy_io && entropy_io->ticks ? entropy_io->ticks(entropy_io->ctx) : 0;
  uint8_t raw[256];
  WifiEntropyError error =
      crypto_entropy_collect(entropy_io, raw, sizeof(raw), entropy_result);
  if (error == WIFI_ENTROPY_OK) {
    if (!sha256_hash(raw, sizeof(raw), out)) {
      error = WIFI_ENTROPY_CRYPTO;
    } else if (entropy_io->cancel(entropy_io->ctx)) {
      error = WIFI_ENTROPY_CANCELLED;
    }
    entropy_result->elapsed_ticks = entropy_io->ticks(entropy_io->ctx) - start;
    if (!error &&
        entropy_result->elapsed_ticks >= 2000u * entropy_io->ticks_per_ms) {
      error = WIFI_ENTROPY_TIMEOUT;
    }
  }
  mbedtls_platform_zeroize(raw, sizeof(raw));
  if (error != WIFI_ENTROPY_OK) {
    mbedtls_platform_zeroize(out, 32);
  }
  entropy_result->generated = error == WIFI_ENTROPY_OK;
  return entropy_result->error = error;
}

const char *wifi_entropy_error_name(WifiEntropyError e) {
  static const char *const names[] = {
      "OK", "ARGUMENT", "IPC_IO", "CANCELLED", "TIMEOUT", "STUCK", "CRYPTO"};
  return (unsigned)e < sizeof(names) / sizeof(*names) ? names[e] : "UNKNOWN";
}
