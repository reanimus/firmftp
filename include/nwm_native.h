/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

// ARM9-only disk adapter for a temporary, private read-only FatFs volume.
bool nwm_disk_ready(void);
uint32_t nwm_disk_sectors(void);
bool nwm_disk_read(void *buffer, uint32_t sector, uint32_t count);
uint32_t nwm_native_command(const void *input,
                            uint32_t input_size,
                            void *output,
                            uint32_t output_size,
                            uint32_t operation,
                            uint32_t offset,
                            uint32_t section);
