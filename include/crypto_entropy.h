/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "wifi_entropy.h"
#include <stddef.h>

/** Collect 16..256 bytes (a multiple of eight) from alternating device lanes.
 * Runs only in application context with a two-second outer deadline. No hash
 * or RNG call occurs here: safe during PSA initialization/reseeding. All output
 * is erased on failure. Repeated-lane checks detect gross source failure only.
 */
WifiEntropyError crypto_entropy_collect(const WifiEntropyIo *io,
                                        uint8_t *out,
                                        size_t size,
                                        WifiEntropyResult *result);

/** Native word source. ARM11 refuses a busy PXI owner without side effects;
 * accepted commands retain their output until completion. ARM9 reads directly.
 */
bool crypto_native_read(void *context, unsigned lane, uint32_t *out);
