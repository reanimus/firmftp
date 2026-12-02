/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
// Shared crypto selection. ARM9 needs only hashes for private NAND reads;
// ARM11 also uses the supplicant and native-entropy-seeded CTR_DRBG. No TLS/OS.
#define MBEDTLS_SHA256_C
#define MBEDTLS_PLATFORM_ZEROIZE_ALT
#if !defined(__ARM9__)
#define MBEDTLS_SHA1_C
#define MBEDTLS_AES_C
#define MBEDTLS_AES_ONLY_128_BIT_KEY_LENGTH
#define MBEDTLS_AES_ROM_TABLES
#define MBEDTLS_CTR_DRBG_C
#define MBEDTLS_CTR_DRBG_USE_128_BIT_KEY
#endif
