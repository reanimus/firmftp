/* SPDX-License-Identifier: GPL-3.0-only */
#include "platform.h"
#include "storage_space.h"

int main(void) {
  // One pending request, executed with IRQs enabled outside PXI ISR.
  for (;;) {
    platform_pxi_service();
    // Yield to the IPC dispatcher between individual FAT sectors. This uses
    // the same application-context owner, never an IRQ or a second thread.
    firmftp_filesystem_space_step();
  }
}
