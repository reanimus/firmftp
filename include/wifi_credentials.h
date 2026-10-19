/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "radio.h"
#include "wifi_entropy.h"
#define WIFI_NONCE_COUNT 32u
#define WIFI_AUTH_FILE_SIZE 1148u
#define WIFI_PSK_FILE_MAX 65u /* 63 printable bytes plus optional CRLF. */
#define WIFI_AUTH_PMK 1u
#define WIFI_AUTH_PASSPHRASE 2u
typedef struct { uint8_t pmk[32],nonce[32]; } WifiAuthMaterial;
typedef enum {
    WIFI_CREDENTIAL_OK, WIFI_CREDENTIAL_ARGUMENT, WIFI_CREDENTIAL_FORMAT,
    WIFI_CREDENTIAL_EXHAUSTED, WIFI_CREDENTIAL_IO, WIFI_CREDENTIAL_CANCELLED,
    WIFI_CREDENTIAL_TIMEOUT, WIFI_CREDENTIAL_PASSPHRASE, WIFI_CREDENTIAL_CRYPTO, WIFI_CREDENTIAL_ENTROPY
} WifiCredentialError;
typedef enum { WIFI_RESERVED, WIFI_ALREADY_USED, WIFI_RESERVE_ERROR } WifiReserveResult;
typedef struct {
    void *ctx;
    /* CREATE_NEW, write marker, sync and close before RESERVED. No removal. */
    WifiReserveResult (*reserve)(void *,const uint8_t pool_id[16],unsigned slot);
    uint32_t (*ticks)(void *);
    bool (*cancel)(void *);
    uint32_t ticks_per_ms;
} WifiNonceIo;
typedef struct {
    WifiCredentialError error;
    uint32_t filesystem_error;
    uint8_t slot;
    bool reserved;
    bool passphrase_derived;
    bool device_nonce;
    WifiEntropyResult entropy;
} WifiCredentialResult;
/* Caller retains private pool bytes; key outputs are zero on failure. The callback
 * is serialized with the sole filesystem owner; five-second selection deadline. */
bool wifi_authfile_valid(const uint8_t *,size_t,const WifiConfig *);
WifiCredentialError wifi_take_nonce(const uint8_t *,size_t,const WifiConfig *,const WifiNonceIo *,
                               WifiAuthMaterial *,WifiCredentialResult *);
/* Mode 1 ignores no alternate input: psk must be NULL/0. Mode 2 requires a
 * separate plaintext file (8..63 printable ASCII bytes, optional LF/CRLF).
 * Derive PBKDF2-HMAC-SHA1, 4096 rounds, 32-byte PMK after nonce reservation.
 * Borrowed inputs and output must not overlap. One application caller; no IRQ.
 * Pump cancellation at most32 HMACs apart; independent30s derivation deadline.
 * All key output is erased on error, including after a durable reservation. */
WifiCredentialError wifi_take_credentials(const uint8_t *,size_t,const WifiConfig *,
                                     const uint8_t *psk,size_t,const WifiNonceIo *,
                                     WifiAuthMaterial *,WifiCredentialResult *);
bool wifi_passphrase_length(const uint8_t *,size_t,size_t *);
WifiCredentialError wifi_derive_pmk(const uint8_t *,size_t,const uint8_t *ssid,size_t,
                              const WifiNonceIo *,uint8_t out[32]);
const char *wifi_credential_error_name(WifiCredentialError);
WifiCredentialError wifi_load_credentials_native(const WifiConfig *,const uint8_t *,size_t,const uint8_t *,WifiAuthMaterial *,WifiCredentialResult *,bool (*cancel)(void));

/* Legacy compatibility API (host regression coverage): saved-key files
 * retain digest/SSID validation. Neither path consumes a host nonce or marker.
 * Fresh device entropy is mandatory; no fallback. Inputs borrowed, app context,
 * output cleared on every failure; same derivation deadline as above. */
WifiCredentialError wifi_device_credentials(const uint8_t *,size_t,const WifiConfig *,
                                       const uint8_t *,size_t,const WifiNonceIo *,
                                       const WifiEntropyIo *,WifiAuthMaterial *,WifiCredentialResult *);

/* Inline private configuration: exactly one borrowed passphrase or 32-byte PMK.
 * Same on-device entropy, erasure, cancellation and derivation requirements. */
WifiCredentialError wifi_inline_credentials(const WifiConfig *,const uint8_t *,size_t,
                                       const uint8_t *,const WifiNonceIo *,const WifiEntropyIo *,
                                       WifiAuthMaterial *,WifiCredentialResult *);
