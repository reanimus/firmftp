/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "m0_platform.h"
#include <stdio.h>
__attribute__((noreturn)) void m3_ip_assert(const char *file,int line)
{
    (void)file; char reason[48]; snprintf(reason,sizeof(reason),"LWIP ASSERT line %d",line);
    m0_fault(reason);
}
