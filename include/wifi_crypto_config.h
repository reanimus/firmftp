/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
// Each CPU owns an independent PSA instance. ARM9 exposes SHA-256 only;
// the library's RNG still requires entropy during initialization.
#define MBEDTLS_PSA_CRYPTO_C
#define PSA_WANT_ALG_SHA_256 1
#define MBEDTLS_PSA_DRIVER_GET_ENTROPY
#define MBEDTLS_PSA_CRYPTO_RNG_STRENGTH 128
#define MBEDTLS_PSA_CRYPTO_RNG_HASH PSA_ALG_SHA_256
#define MBEDTLS_PSA_RNG_RESEED_INTERVAL 10000
#define MBEDTLS_AES_ONLY_128_BIT_KEY_LENGTH
#define MBEDTLS_AES_ROM_TABLES
#define MBEDTLS_PLATFORM_ZEROIZE_ALT

// No persistent keys, file backend, threads or dynamically growing key store.
// Fixed AES key buffers also keep key import independent of heap availability.
#define MBEDTLS_PSA_STATIC_KEY_SLOTS
#define MBEDTLS_PSA_KEY_SLOT_COUNT 4
#define MBEDTLS_PSA_STATIC_KEY_SLOT_BUFFER_SIZE 16

// All calls run synchronously in their owning CPU's application context;
// input/output buffers are not concurrently modified across a trust boundary.
#define MBEDTLS_PSA_ASSUME_EXCLUSIVE_BUFFERS
#if defined(__ARM9__)
#define MBEDTLS_HMAC_DRBG_C
#define MBEDTLS_MD_C
#else
#define MBEDTLS_CTR_DRBG_C
#define PSA_WANT_ALG_SHA_1 1
#define PSA_WANT_KEY_TYPE_AES 1
#define PSA_WANT_ALG_ECB_NO_PADDING 1
#endif
