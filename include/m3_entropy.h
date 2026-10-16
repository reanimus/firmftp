/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    M3_ENTROPY_OK, M3_ENTROPY_ARGUMENT, M3_ENTROPY_IO, M3_ENTROPY_CANCELLED,
    M3_ENTROPY_TIMEOUT, M3_ENTROPY_STUCK, M3_ENTROPY_CRYPTO
} M3EntropyError;
typedef struct {
    void *ctx;
    /* One bounded 32-bit ARM9 PRNG read. lane0=10011000, lane1=10011010.
     * App context only; callback must finish or enter a diagnosed terminal stop.
     * Never substitute a clock, constant seed register or host pool on failure. */
    bool (*read)(void *,unsigned lane,uint32_t *);
    uint32_t (*ticks)(void *);
    bool (*cancel)(void *);
    uint32_t ticks_per_ms;
} M3EntropyIo;
typedef struct {
    M3EntropyError error;
    uint32_t words,elapsed_ticks;
    bool generated;
} M3EntropyResult;
/* Fixed 64 reads, 256 raw bytes -> SHA-256 -> MbedTLS AES-128 CTR_DRBG.
 * Fresh seeding per call; one 32-byte SNonce, no retained generator or heap.
 * Outer deadline2s; inherited native IPC has its own5s terminal deadline.
 * Stuck-source checks detect gross failure, not a measured entropy guarantee.
 * No raw samples, digests, state or nonce may be logged. Output zero on error. */
M3EntropyError m3_entropy_nonce(const M3EntropyIo *,uint8_t out[32],M3EntropyResult *);
const char *m3_entropy_error_name(M3EntropyError);
