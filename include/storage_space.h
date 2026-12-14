/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>

// Project command outside the donor's sequential IDs: no inputs, one output.
// Reads the mounted SD volume's cached geometry, allocation and mount status.
#define IPC_CMD9_FSPACE 0x4010u
#define STORAGE_SPACE_TOTAL_VALID 1u
#define STORAGE_SPACE_FREE_VALID 2u
typedef struct {
  uint64_t total_bytes;
  uint64_t free_bytes;
  uint32_t valid;
  uint32_t dirty_on_mount;
  uint32_t reserved[2];
} StorageSpace;
_Static_assert(sizeof(StorageSpace) == 32,
               "Space snapshot owns one cache line");

// ARM9 application context; never scans FAT, starts disk I/O or exposes NAND.
uint32_t firmftp_filesystem_space(StorageSpace *space);

// ARM9 main loop only, between dispatched requests. Counts at most one FAT
// sector; ordinary disk deadlines apply, including a dirty-window flush.
// No mount or retained IPC buffer. Unmounted/unsupported volumes do no work.
void firmftp_filesystem_space_step(void);
