/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// One ARM11-owned send buffer. The descriptor carries the exact PNG length.
// ARM9 supplies the directory and filename, never a caller-supplied path.
#define IPC_CMD9_SCREENSHOT_SAVE 0x4840u
#define SCREENSHOT_MAX_BYTES (600u * 1024u)

// Both buffers use the 3DS's rotated RGB565 framebuffer layout. The caller
// owns the aligned result until successful submission transfers ownership.
uint8_t *screenshot_encode(const uint16_t *top,
                           const uint16_t *bottom,
                           size_t *size);
bool screenshot_submit_native(uint8_t *png, size_t size);
bool screenshot_result_native(uint32_t *result);
uint32_t screenshot_save_native(const uint8_t *png, uint32_t size);
