/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ff_wpa_build.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "includes.h"
#include "common.h"
#include "crypto/crypto.h"
#include "ff_wpa_port.h"
#include "mbedtls/sha1.h"
#include "mbedtls/aes.h"
#include "tinycrypt/sha256.h"
#pragma GCC diagnostic pop
int sha1_vector(size_t n, const u8 *p[], const size_t len[], u8 *out) {
  if (!ff_wpa_crypto_step()) {
    return -1;
  }
  mbedtls_sha1_context h;
  mbedtls_sha1_init(&h);
  int e = mbedtls_sha1_starts(&h);
  for (size_t i = 0; !e && i < n; ++i) {
    e = mbedtls_sha1_update(&h, p[i], len[i]);
  }
  if (!e) {
    e = mbedtls_sha1_finish(&h, out);
  }
  mbedtls_sha1_free(&h);
  return e;
}

int sha256_vector(size_t n, const u8 *p[], const size_t len[], u8 *out) {
  struct tc_sha256_state_struct h;
  int ok = tc_sha256_init(&h);
  for (size_t i = 0; ok && i < n; ++i) {
    ok = tc_sha256_update(&h, p[i], len[i]);
  }
  if (ok) {
    ok = tc_sha256_final(out, &h);
  }
  forced_memzero(&h, sizeof(h));
  return ok ? 0 : -1;
}

void *aes_encrypt_init(const u8 *key, size_t n) {
  if (n != 16) {
    return NULL;
  }
  mbedtls_aes_context *c = os_zalloc(sizeof(*c));
  if (!c) {
    return NULL;
  }
  mbedtls_aes_init(c);
  if (mbedtls_aes_setkey_enc(c, key, 128)) {
    os_free(c);
    return NULL;
  }
  return c;
}

int aes_encrypt(void *ctx, const u8 *in, u8 *out) {
  return mbedtls_aes_crypt_ecb(ctx, MBEDTLS_AES_ENCRYPT, in, out);
}

void aes_encrypt_deinit(void *ctx) {
  if (ctx) {
    mbedtls_aes_free(ctx);
    os_free(ctx);
  }
}

void *aes_decrypt_init(const u8 *key, size_t n) {
  if (n != 16) {
    return NULL;
  }
  mbedtls_aes_context *c = os_zalloc(sizeof(*c));
  if (!c) {
    return NULL;
  }
  mbedtls_aes_init(c);
  if (mbedtls_aes_setkey_dec(c, key, 128)) {
    os_free(c);
    return NULL;
  }
  return c;
}

int aes_decrypt(void *ctx, const u8 *in, u8 *out) {
  return mbedtls_aes_crypt_ecb(ctx, MBEDTLS_AES_DECRYPT, in, out);
}

void aes_decrypt_deinit(void *ctx) {
  if (ctx) {
    mbedtls_aes_free(ctx);
    os_free(ctx);
  }
}
