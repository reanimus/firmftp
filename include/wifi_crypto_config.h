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
#if defined(__ARM9__)
#define MBEDTLS_AES_ONLY_128_BIT_KEY_LENGTH
#endif
#define MBEDTLS_AES_ROM_TABLES
#define MBEDTLS_PLATFORM_ZEROIZE_ALT

// No persistent keys, file backend, threads or dynamically growing key store.
// Fixed AES key buffers also keep key import independent of heap availability.
#define MBEDTLS_PSA_STATIC_KEY_SLOTS
#if defined(__ARM9__)
#define MBEDTLS_PSA_KEY_SLOT_COUNT 4
#define MBEDTLS_PSA_STATIC_KEY_SLOT_BUFFER_SIZE 16
#else
#define MBEDTLS_PSA_KEY_SLOT_COUNT 16
#define MBEDTLS_PSA_STATIC_KEY_SLOT_BUFFER_SIZE 1024
#endif

// All calls run synchronously in their owning CPU's application context;
// input/output buffers are not concurrently modified across a trust boundary.
#define MBEDTLS_PSA_ASSUME_EXCLUSIVE_BUFFERS
#if defined(__ARM9__)
#define MBEDTLS_HMAC_DRBG_C
#define MBEDTLS_MD_C
#else
#define MBEDTLS_HAVE_TIME
#define MBEDTLS_PLATFORM_MS_TIME_ALT
#define MBEDTLS_HAVE_TIME_DATE
#define MBEDTLS_PLATFORM_C
#include <time.h>
time_t update_tls_time(time_t *output);
#define MBEDTLS_PLATFORM_TIME_MACRO update_tls_time
#define MBEDTLS_CTR_DRBG_C
#define PSA_WANT_ALG_SHA_1 1
#define PSA_WANT_KEY_TYPE_AES 1
#define PSA_WANT_ALG_ECB_NO_PADDING 1
// HTTPS updater: ephemeral ECDHE, authenticated AES-GCM or ChaCha20-Poly1305
// and X.509 signatures. AES keys of 128 and 256 bits are both available on
// this CPU. HKDF extract/expand is the TLS 1.3 key schedule; the TLS 1.2 PRF
// remains for servers that negotiate the older protocol.
#define PSA_WANT_ALG_GCM 1
#define PSA_WANT_ALG_CHACHA20_POLY1305 1
#define PSA_WANT_KEY_TYPE_CHACHA20 1
#define PSA_WANT_ALG_SHA_384 1
#define PSA_WANT_ALG_SHA_512 1
#define PSA_WANT_ALG_HMAC 1
#define PSA_WANT_ALG_TLS12_PRF 1
#define PSA_WANT_ALG_HKDF_EXTRACT 1
#define PSA_WANT_ALG_HKDF_EXPAND 1
#define PSA_WANT_KEY_TYPE_HMAC 1
#define PSA_WANT_KEY_TYPE_DERIVE 1
#define PSA_WANT_ALG_ECDH 1
#define PSA_WANT_ALG_ECDSA 1
#define PSA_WANT_ALG_RSA_PKCS1V15_SIGN 1
#define PSA_WANT_ALG_RSA_PSS 1
#define PSA_WANT_KEY_TYPE_RSA_PUBLIC_KEY 1
#define PSA_WANT_KEY_TYPE_RSA_KEY_PAIR_BASIC 1
#define PSA_WANT_KEY_TYPE_ECC_PUBLIC_KEY 1
#define PSA_WANT_KEY_TYPE_ECC_KEY_PAIR_BASIC 1
#define PSA_WANT_KEY_TYPE_ECC_KEY_PAIR_GENERATE 1
#define PSA_WANT_KEY_TYPE_ECC_KEY_PAIR_IMPORT 1
#define PSA_WANT_KEY_TYPE_ECC_KEY_PAIR_EXPORT 1
#define PSA_WANT_ECC_SECP_R1_256 1
#define PSA_WANT_ECC_SECP_R1_384 1
// X25519 key agreement only; certificates still use the two NIST curves.
#define PSA_WANT_ECC_MONTGOMERY_255 1
#define MBEDTLS_PK_C
#define MBEDTLS_PK_PARSE_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_BASE64_C
#define MBEDTLS_PEM_PARSE_C
#endif
