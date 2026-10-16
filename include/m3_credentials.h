/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "m2_radio.h"
#include "m3_entropy.h"
#define M3_NONCE_COUNT 32u
#define M3_AUTH_FILE_SIZE 1148u
#define M3_PSK_FILE_MAX 65u /* 63 printable bytes plus optional CRLF. */
#define M3_AUTH_PMK 1u
#define M3_AUTH_PASSPHRASE 2u
typedef struct { uint8_t pmk[32],nonce[32]; } M3AuthMaterial;
typedef enum {
    M3_CREDENTIAL_OK, M3_CREDENTIAL_ARGUMENT, M3_CREDENTIAL_FORMAT,
    M3_CREDENTIAL_EXHAUSTED, M3_CREDENTIAL_IO, M3_CREDENTIAL_CANCELLED,
    M3_CREDENTIAL_TIMEOUT, M3_CREDENTIAL_PASSPHRASE, M3_CREDENTIAL_CRYPTO, M3_CREDENTIAL_ENTROPY
} M3CredentialError;
typedef enum { M3_RESERVED, M3_ALREADY_USED, M3_RESERVE_ERROR } M3ReserveResult;
typedef struct {
    void *ctx;
    /* CREATE_NEW, write marker, sync and close before RESERVED. No removal. */
    M3ReserveResult (*reserve)(void *,const uint8_t pool_id[16],unsigned slot);
    uint32_t (*ticks)(void *);
    bool (*cancel)(void *);
    uint32_t ticks_per_ms;
} M3NonceIo;
typedef struct {
    M3CredentialError error;
    uint32_t filesystem_error;
    uint8_t slot;
    bool reserved;
    bool passphrase_derived;
    bool device_nonce;
    M3EntropyResult entropy;
} M3CredentialResult;
/* Caller retains private pool bytes; key outputs are zero on failure. The callback
 * is serialized with the sole filesystem owner; five-second selection deadline. */
bool m3_authfile_valid(const uint8_t *,size_t,const M2Config *);
M3CredentialError m3_take_nonce(const uint8_t *,size_t,const M2Config *,const M3NonceIo *,
                               M3AuthMaterial *,M3CredentialResult *);
/* Mode 1 ignores no alternate input: psk must be NULL/0. Mode 2 requires a
 * separate plaintext file (8..63 printable ASCII bytes, optional LF/CRLF).
 * Derive PBKDF2-HMAC-SHA1, 4096 rounds, 32-byte PMK after nonce reservation.
 * Borrowed inputs and output must not overlap. One application caller; no IRQ.
 * Pump cancellation at most32 HMACs apart; independent30s derivation deadline.
 * All key output is erased on error, including after a durable reservation. */
M3CredentialError m3_take_credentials(const uint8_t *,size_t,const M2Config *,
                                     const uint8_t *psk,size_t,const M3NonceIo *,
                                     M3AuthMaterial *,M3CredentialResult *);
bool m3_passphrase_length(const uint8_t *,size_t,size_t *);
M3CredentialError m3_derive_pmk(const uint8_t *,size_t,const uint8_t *ssid,size_t,
                              const M3NonceIo *,uint8_t out[32]);
const char *m3_credential_error_name(M3CredentialError);
M3CredentialError m3_load_credentials_native(const M2Config *,const uint8_t *,size_t,const uint8_t *,M3AuthMaterial *,M3CredentialResult *,bool (*cancel)(void));

/* Legacy compatibility API (host regression coverage): saved-key files
 * retain digest/SSID validation. Neither path consumes a host nonce or marker.
 * Fresh device entropy is mandatory; no fallback. Inputs borrowed, app context,
 * output cleared on every failure; same derivation deadline as above. */
M3CredentialError m3_device_credentials(const uint8_t *,size_t,const M2Config *,
                                       const uint8_t *,size_t,const M3NonceIo *,
                                       const M3EntropyIo *,M3AuthMaterial *,M3CredentialResult *);

/* Inline private configuration: exactly one borrowed passphrase or 32-byte PMK.
 * Same on-device entropy, erasure, cancellation and derivation requirements. */
M3CredentialError m3_inline_credentials(const M2Config *,const uint8_t *,size_t,
                                       const uint8_t *,const M3NonceIo *,const M3EntropyIo *,
                                       M3AuthMaterial *,M3CredentialResult *);
