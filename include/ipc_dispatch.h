/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>

// ARM9 application context only, after PXI has received the command's exact
// argument count. Validates before cache access, acquires input buffers, checks
// paths, performs one operation, then publishes output buffers even on an
// operation failure. The PXI layer retains serialization and reply ownership.
uint32_t firmftp_ipc_dispatch(uint32_t command, const uint32_t *arguments);
