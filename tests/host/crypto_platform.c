/* SPDX-License-Identifier: GPL-3.0-only */
#include "crypto_platform.h"
#include "mbedtls/platform.h"
#include <string.h>

// Synthetic entropy only, linked by host test commands, never native Makefiles.
// Cryptographic known-answer tests use independent vectors, not these bytes.
bool test_crypto_entropy_failure;
size_t test_crypto_entropy_calls;
int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,
                                 size_t *estimate_bits,
                                 unsigned char *output,
                                 size_t size) {
  *estimate_bits = 0;
  ++test_crypto_entropy_calls;
  if (flags || test_crypto_entropy_failure) {
    memset(output, 0, size);
    return PSA_ERROR_INSUFFICIENT_ENTROPY;
  }
  for (size_t i = 0; i < size; ++i) {
    output[i] = (unsigned char)(i * 73 + test_crypto_entropy_calls * 19);
  }
  *estimate_bits = 8 * size;
  return PSA_SUCCESS;
}
