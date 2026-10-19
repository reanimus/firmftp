/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "wifi_entropy.h"
#include "wifi_auth.h"
#include "radio.h"
#include "mbedtls/ctr_drbg.h"
#include <string.h>

typedef struct {
  uint8_t bytes[32];
  bool used;
} Seed;

static int entropy(void *ctx, unsigned char *out, size_t n) {
  Seed *s = ctx;
  if (n != sizeof(s->bytes) || s->used) {
    return -1;
  }
  memcpy(out, s->bytes, n);
  s->used = true;
  return 0;
}

WifiEntropyError wifi_entropy_nonce(const WifiEntropyIo *entropy_io,
                                    uint8_t out[32],
                                    WifiEntropyResult *entropy_result) {
  if (out) {
    wifi_secret_clear(out, 32);
  }
  if (!entropy_result) {
    return WIFI_ENTROPY_ARGUMENT;
  }
  memset(entropy_result, 0, sizeof(*entropy_result));
  if (!out || !entropy_io || !entropy_io->read || !entropy_io->ticks ||
      !entropy_io->cancel || !entropy_io->ticks_per_ms ||
      entropy_io->ticks_per_ms > UINT32_MAX / 2000u) {
    return entropy_result->error = WIFI_ENTROPY_ARGUMENT;
  }
  uint8_t raw[256] = {0};
  uint32_t previous[2] = {0};
  Seed seed = {0};
  mbedtls_ctr_drbg_context drbg;
  mbedtls_ctr_drbg_init(&drbg);
  uint32_t start = entropy_io->ticks(entropy_io->ctx);
  for (unsigned i = 0; i < 64; ++i) {
    if (entropy_io->cancel(entropy_io->ctx)) {
      entropy_result->error = WIFI_ENTROPY_CANCELLED;
      goto done;
    }
    if ((uint32_t)(entropy_io->ticks(entropy_io->ctx) - start) >=
        2000u * entropy_io->ticks_per_ms) {
      entropy_result->error = WIFI_ENTROPY_TIMEOUT;
      goto done;
    }
    uint32_t word = 0;
    unsigned lane = i & 1u;
    if (!entropy_io->read(entropy_io->ctx, lane, &word)) {
      wifi_secret_clear(&word, sizeof(word));
      entropy_result->error = WIFI_ENTROPY_IO;
      goto done;
    }
    ++entropy_result->words;
    if (i >= 2 && word == previous[lane]) {
      wifi_secret_clear(&word, sizeof(word));
      entropy_result->error = WIFI_ENTROPY_STUCK;
      goto done;
    }
    previous[lane] = word;
    for (unsigned j = 0; j < 4; ++j) {
      raw[4 * i + j] = (uint8_t)(word >> (8 * j));
    }
    wifi_secret_clear(&word, sizeof(word));
  }
  if (!radio_sha256(raw, sizeof(raw), seed.bytes)) {
    entropy_result->error = WIFI_ENTROPY_CRYPTO;
    goto done;
  }
  mbedtls_ctr_drbg_set_entropy_len(&drbg, sizeof(seed.bytes));
  static const unsigned char personal[] = "firmftp 3ds snonce v1";
  if (mbedtls_ctr_drbg_set_nonce_len(&drbg, 0) ||
      mbedtls_ctr_drbg_seed(
          &drbg, entropy, &seed, personal, sizeof(personal) - 1) ||
      mbedtls_ctr_drbg_random(&drbg, out, 32)) {
    entropy_result->error = WIFI_ENTROPY_CRYPTO;
    goto done;
  }
  if (entropy_io->cancel(entropy_io->ctx)) {
    entropy_result->error = WIFI_ENTROPY_CANCELLED;
  } else if ((uint32_t)(entropy_io->ticks(entropy_io->ctx) - start) >=
             2000u * entropy_io->ticks_per_ms) {
    entropy_result->error = WIFI_ENTROPY_TIMEOUT;
  } else {
    entropy_result->generated = true;
  }
done:
  entropy_result->elapsed_ticks = entropy_io->ticks(entropy_io->ctx) - start;
  mbedtls_ctr_drbg_free(&drbg);
  wifi_secret_clear(raw, sizeof(raw));
  wifi_secret_clear(previous, sizeof(previous));
  wifi_secret_clear(&seed, sizeof(seed));
  if (entropy_result->error) {
    wifi_secret_clear(out, 32);
  }
  return entropy_result->error;
}

const char *wifi_entropy_error_name(WifiEntropyError e) {
  static const char *const names[] = {
      "OK", "ARGUMENT", "IPC_IO", "CANCELLED", "TIMEOUT", "STUCK", "CRYPTO"};
  return (unsigned)e < sizeof(names) / sizeof(*names) ? names[e] : "UNKNOWN";
}
