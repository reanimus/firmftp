/* SPDX-License-Identifier: GPL-3.0-only */
#include "sd_eject.h"
#include "drivers/pxi.h"
#include "drivers/tmio.h"

// Shared only between the ARM9 foreground and TMIO ISR. The latch is
// monotonic, so simultaneous detection in both contexts is harmless.
static volatile bool watching, removed;

void sd_eject_irq(void) {
  if (watching && !removed) {
    removed = true;
    getPxiRegs()->sync_sent = SD_EJECT_SIGNAL;
  }
}

bool sd_eject_poll(void) {
  if (watching && !removed && !TMIO_cardDetected()) {
    sd_eject_irq();
  }
  return removed;
}

void sd_eject_watch(void) {
  watching = true;
}
