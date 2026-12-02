/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "mbedtls/sha256.h"

/** Owned, allocation-free SHA-256 state. Initialize with sha256_start();
 * do not copy it to snapshot a running digest. No state crosses IPC or disk.
 */
typedef struct {
  mbedtls_sha256_context backend;
  bool active;
} Sha256Context;

/** Start a fresh context. Returns false for NULL or backend failure. */
bool sha256_start(Sha256Context *context);
/** Append bytes. NULL data is rejected even for zero bytes. Failure erases the
 * context; callers must start again. A successful zero-byte update is a no-op.
 */
bool sha256_update(Sha256Context *context, const void *data, size_t size);
/** Finish into 32 bytes and erase the context on both success and failure.
 * A non-NULL output is cleared on failure. Output must not overlap the context.
 */
bool sha256_finish(uint8_t digest[32], Sha256Context *context);
/** Finish a cloned state without consuming the running context. */
bool sha256_snapshot(uint8_t digest[32], const Sha256Context *context);
/** Erase a context, including inactive state; accepts NULL. */
void sha256_clear(Sha256Context *context);
/** Hash a single non-NULL buffer. No allocation or retained state. */
bool sha256_hash(const void *data, size_t size, uint8_t digest[32]);
