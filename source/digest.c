/* SPDX-License-Identifier: GPL-3.0-only */
#include "digest.h"
#include "mbedtls/platform_util.h"
#include <string.h>

// Shared by both CPUs and host tests. Volatile byte stores remain observable
// under optimization/LTO; ARM9 does not need the supplicant to erase a context.
void mbedtls_platform_zeroize(void *buffer, size_t size) {
  volatile uint8_t *bytes = buffer;
  while (size--) {
    *bytes++ = 0;
  }
}

void sha256_clear(Sha256Context *context) {
  if (context) {
    mbedtls_platform_zeroize(context, sizeof(*context));
  }
}

bool sha256_start(Sha256Context *context) {
  if (!context) {
    return false;
  }
  memset(context, 0, sizeof(*context));
  mbedtls_sha256_init(&context->backend);
  if (mbedtls_sha256_starts(&context->backend, 0)) {
    sha256_clear(context);
    return false;
  }
  context->active = true;
  return true;
}

bool sha256_update(Sha256Context *context, const void *data, size_t size) {
  if (!context || !context->active || !data ||
      mbedtls_sha256_update(&context->backend, data, size)) {
    sha256_clear(context);
    return false;
  }
  return true;
}

bool sha256_finish(uint8_t digest[32], Sha256Context *context) {
  bool ok = context && context->active && digest &&
            mbedtls_sha256_finish(&context->backend, digest) == 0;
  if (!ok && digest) {
    memset(digest, 0, 32);
  }
  sha256_clear(context);
  return ok;
}

bool sha256_snapshot(uint8_t digest[32], const Sha256Context *context) {
  Sha256Context copy = {0};
  if (context && context->active) {
    mbedtls_sha256_init(&copy.backend);
    mbedtls_sha256_clone(&copy.backend, &context->backend);
    copy.active = true;
  }
  return sha256_finish(digest, &copy);
}

bool sha256_hash(const void *data, size_t size, uint8_t digest[32]) {
  if (!digest) {
    return false;
  }
  Sha256Context context;
  if (!sha256_start(&context) || !sha256_update(&context, data, size)) {
    if (digest) {
      memset(digest, 0, 32);
    }
    return false;
  }
  return sha256_finish(digest, &context);
}
