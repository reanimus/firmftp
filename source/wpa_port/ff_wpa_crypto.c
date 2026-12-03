/* SPDX-License-Identifier: GPL-3.0-only */
#include "ff_wpa_build.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "includes.h"
#include "common.h"
#include "crypto/crypto.h"
#include "ff_wpa_port.h"
#include "psa/crypto.h"
#include "digest.h"
#pragma GCC diagnostic pop

int sha1_vector(size_t count,
                const u8 *buffers[],
                const size_t lengths[],
                u8 *out) {
  if (!ff_wpa_crypto_step() || psa_crypto_init() != PSA_SUCCESS) {
    return -1;
  }
  psa_hash_operation_t operation = PSA_HASH_OPERATION_INIT;
  psa_status_t status = psa_hash_setup(&operation, PSA_ALG_SHA_1);
  for (size_t i = 0; status == PSA_SUCCESS && i < count; ++i) {
    status = psa_hash_update(&operation, buffers[i], lengths[i]);
  }
  size_t written = 0;
  if (status == PSA_SUCCESS) {
    status = psa_hash_finish(&operation, out, 20, &written);
  }
  psa_hash_abort(&operation);
  if (status != PSA_SUCCESS || written != 20) {
    forced_memzero(out, 20);
    return -1;
  }
  return 0;
}

int sha256_vector(size_t count,
                  const u8 *buffers[],
                  const size_t lengths[],
                  u8 *out) {
  Sha256Context context;
  bool ok = sha256_start(&context);
  for (size_t i = 0; ok && i < count; ++i) {
    ok = sha256_update(&context, buffers[i], lengths[i]);
  }
  if (ok) {
    ok = sha256_finish(out, &context);
  }
  sha256_clear(&context);
  if (!ok) {
    forced_memzero(out, 32);
  }
  return ok ? 0 : -1;
}

// The supplicant owns this adapter until deinit. Key bytes live in bounded PSA
// volatile slots; no imported key is persisted or shared with radio key slots.
typedef struct {
  psa_key_id_t key;
} AesContext;

static void *aes_init(const u8 *key, size_t size, psa_key_usage_t usage) {
  if (!key || size != 16 || psa_crypto_init() != PSA_SUCCESS) {
    return NULL;
  }
  AesContext *context = os_zalloc(sizeof(*context));
  if (!context) {
    return NULL;
  }
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
  psa_set_key_bits(&attributes, 128);
  psa_set_key_algorithm(&attributes, PSA_ALG_ECB_NO_PADDING);
  psa_set_key_usage_flags(&attributes, usage);
  psa_status_t status = psa_import_key(&attributes, key, size, &context->key);
  psa_reset_key_attributes(&attributes);
  if (status != PSA_SUCCESS) {
    os_free(context);
    return NULL;
  }
  return context;
}

void *aes_encrypt_init(const u8 *key, size_t size) {
  return aes_init(key, size, PSA_KEY_USAGE_ENCRYPT);
}

void *aes_decrypt_init(const u8 *key, size_t size) {
  return aes_init(key, size, PSA_KEY_USAGE_DECRYPT);
}

static int aes_block(void *opaque, const u8 *input, u8 *output, bool encrypt) {
  if (!opaque || !input || !output) {
    return -1;
  }
  AesContext *context = opaque;
  // Upstream callers use in-place blocks. Keep PSA input/output disjoint to
  // honor MBEDTLS_PSA_ASSUME_EXCLUSIVE_BUFFERS without changing that interface.
  uint8_t result[16];
  size_t written = 0;
  psa_status_t status = encrypt ? psa_cipher_encrypt(context->key,
                                                     PSA_ALG_ECB_NO_PADDING,
                                                     input,
                                                     16,
                                                     result,
                                                     sizeof(result),
                                                     &written)
                                : psa_cipher_decrypt(context->key,
                                                     PSA_ALG_ECB_NO_PADDING,
                                                     input,
                                                     16,
                                                     result,
                                                     sizeof(result),
                                                     &written);
  bool ok = status == PSA_SUCCESS && written == sizeof(result);
  if (ok) {
    memcpy(output, result, sizeof(result));
  } else {
    forced_memzero(output, 16);
  }
  forced_memzero(result, sizeof(result));
  return ok ? 0 : -1;
}

int aes_encrypt(void *context, const u8 *input, u8 *output) {
  return aes_block(context, input, output, true);
}

int aes_decrypt(void *context, const u8 *input, u8 *output) {
  return aes_block(context, input, output, false);
}

void aes_encrypt_deinit(void *opaque) {
  AesContext *context = opaque;
  if (context) {
    psa_destroy_key(context->key);
    forced_memzero(context, sizeof(*context));
    os_free(context);
  }
}

void aes_decrypt_deinit(void *context) {
  aes_encrypt_deinit(context);
}
