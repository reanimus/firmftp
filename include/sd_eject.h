/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>

// PXI SYNC has a dedicated byte in each direction, independent of the command
// FIFO and its IRQ byte. PXI_init clears it. ARM9 only publishes this one edge.
#define SD_EJECT_SIGNAL 0x53u

// ARM9. Arm after the slot first reports media. Removal is terminal even if
// another card appears while a request still owns an IPC buffer.
void sd_eject_watch(void);
void sd_eject_irq(void);
bool sd_eject_poll(void);

// ARM11. Safe to sample while an unrelated filesystem request is outstanding.
bool sd_eject_received(void);
