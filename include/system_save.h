/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
  SYSTEM_SAVE_MAX = 2 * 1024 * 1024,
  SYSTEM_CONFIG_SIZE = 0x8000
};
typedef enum {
  SYSTEM_SAVE_OK = 0,
  SYSTEM_SAVE_FORMAT = 400,
  SYSTEM_SAVE_HASH,
  SYSTEM_SAVE_CANCELLED,
  SYSTEM_SAVE_NOT_FOUND,
  SYSTEM_SAVE_PROFILES
} SystemSaveError;

/**
 * Extract only /config from a bounded DISA system save. All buffers are
 * borrowed, disjoint and private; workspace must be at least image_size bytes.
 * Validates active-table SHA-256 and the IVFC path of every consumed block, not
 * the CMAC. Supports one/two partitions and fragmented SAVE allocation chains.
 * Calls cancel between bounded copy/hash operations. Wipes output on every
 * failure; the caller must erase image, workspace and successful output before
 * freeing.
 */
SystemSaveError system_save_config(const uint8_t *image,
                                   size_t image_size,
                                   uint8_t *workspace,
                                   size_t workspace_size,
                                   uint8_t output[SYSTEM_CONFIG_SIZE],
                                   bool (*cancel)(void));
