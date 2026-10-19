/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
  WIFI_ENTROPY_OK,
  WIFI_ENTROPY_ARGUMENT,
  WIFI_ENTROPY_IO,
  WIFI_ENTROPY_CANCELLED,
  WIFI_ENTROPY_TIMEOUT,
  WIFI_ENTROPY_STUCK,
  WIFI_ENTROPY_CRYPTO
} WifiEntropyError;

typedef struct {
  void *ctx;
  // One bounded 32-bit ARM9 PRNG read. lane0=10011000, lane1=10011010.
  // App context only; callback must finish or enter a diagnosed terminal stop.
  // Never substitute a clock, constant seed register or host pool on failure.
  bool (*read)(void *, unsigned lane, uint32_t *);
  uint32_t (*ticks)(void *);
  bool (*cancel)(void *);
  uint32_t ticks_per_ms;
} WifiEntropyIo;

typedef struct {
  WifiEntropyError error;
  uint32_t words;
  uint32_t elapsed_ticks;
  bool generated;
} WifiEntropyResult;

// Fixed 64 reads, 256 raw bytes -> SHA-256 -> MbedTLS AES-128 CTR_DRBG.
// Fresh seeding per call; one 32-byte SNonce, no retained generator or heap.
// Outer deadline2s; inherited native IPC has its own5s terminal deadline.
// Stuck-source checks detect gross failure, not a measured entropy guarantee.
// No raw samples, digests, state or nonce may be logged. Output zero on error.
WifiEntropyError wifi_entropy_nonce(const WifiEntropyIo *entropy_io,
                                    uint8_t out[32],
                                    WifiEntropyResult *entropy_result);
const char *wifi_entropy_error_name(WifiEntropyError e);
