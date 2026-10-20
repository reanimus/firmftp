/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

// ARM9 application context. The PXI receiver owns the argument words and has
// received exactly the count encoded by command. Validate before any cache
// maintenance or shared-pointer access. This is corruption containment, not an
// isolation boundary against a malicious ARM11 program.
bool firmftp_ipc_valid(uint32_t command, const uint32_t *arguments);

// Called only after structural validation and send-buffer invalidation.
bool firmftp_ipc_paths_valid(uint32_t command, const uint32_t *arguments);
bool firmftp_ipc_string_valid(const char *text, uint32_t capacity);
