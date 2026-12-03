/* SPDX-License-Identifier: GPL-3.0-only */
#include "crypto_entropy.h"
#include "mbedtls/platform_util.h"
#include <string.h>

WifiEntropyError crypto_entropy_collect(const WifiEntropyIo *entropy_io,
                                        uint8_t *out,
                                        size_t size,
                                        WifiEntropyResult *entropy_result) {
  if (out && size <= 256) {
    mbedtls_platform_zeroize(out, size);
  }
  if (!entropy_result) {
    return WIFI_ENTROPY_ARGUMENT;
  }
  memset(entropy_result, 0, sizeof(*entropy_result));
  if (!out || size < 16 || size > 256 || size % 8 || !entropy_io ||
      !entropy_io->read || !entropy_io->ticks || !entropy_io->cancel ||
      !entropy_io->ticks_per_ms ||
      entropy_io->ticks_per_ms > UINT32_MAX / 2000u) {
    return entropy_result->error = WIFI_ENTROPY_ARGUMENT;
  }
  uint32_t previous[2] = {0};
  uint32_t start = entropy_io->ticks(entropy_io->ctx);
  for (unsigned i = 0; i < size / 4; ++i) {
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
      mbedtls_platform_zeroize(&word, sizeof(word));
      entropy_result->error = WIFI_ENTROPY_IO;
      goto done;
    }
    ++entropy_result->words;
    if (i >= 2 && word == previous[lane]) {
      mbedtls_platform_zeroize(&word, sizeof(word));
      entropy_result->error = WIFI_ENTROPY_STUCK;
      goto done;
    }
    previous[lane] = word;
    for (unsigned j = 0; j < 4; ++j) {
      out[4 * i + j] = (uint8_t)(word >> (8 * j));
    }
    mbedtls_platform_zeroize(&word, sizeof(word));
  }
  if (entropy_io->cancel(entropy_io->ctx)) {
    entropy_result->error = WIFI_ENTROPY_CANCELLED;
  } else if ((uint32_t)(entropy_io->ticks(entropy_io->ctx) - start) >=
             2000u * entropy_io->ticks_per_ms) {
    entropy_result->error = WIFI_ENTROPY_TIMEOUT;
  }
done:
  entropy_result->elapsed_ticks = entropy_io->ticks(entropy_io->ctx) - start;
  mbedtls_platform_zeroize(previous, sizeof(previous));
  if (entropy_result->error) {
    mbedtls_platform_zeroize(out, size);
  }
  return entropy_result->error;
}
