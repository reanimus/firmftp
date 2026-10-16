/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "m0_platform.h"
int main(void)
{
    /* One pending request, executed with IRQs enabled outside PXI ISR. */
    for (;;) m0_pxi_service();
}
