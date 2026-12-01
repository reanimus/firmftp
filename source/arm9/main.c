/* SPDX-License-Identifier: GPL-3.0-only */
#include "platform.h"

int main(void) {
  // One pending request, executed with IRQs enabled outside PXI ISR.
  for (;;) {
    platform_pxi_service();
  }
}
