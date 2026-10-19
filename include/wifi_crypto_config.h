/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* WPA2 SHA-1/AES and CTR_DRBG with a native ARM9 entropy callback; no TLS/OS. */
#define MBEDTLS_SHA1_C
#define MBEDTLS_AES_C
#define MBEDTLS_AES_ONLY_128_BIT_KEY_LENGTH
#define MBEDTLS_AES_ROM_TABLES
#define MBEDTLS_PLATFORM_ZEROIZE_ALT
#define MBEDTLS_CTR_DRBG_C
#define MBEDTLS_CTR_DRBG_USE_128_BIT_KEY
