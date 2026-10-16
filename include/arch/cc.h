/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>
#include "ftp_memory.h"
uint32_t m3_ip_random(void);
__attribute__((noreturn)) void m3_ip_assert(const char *,int);
#define LWIP_RAND() m3_ip_random()
#define LWIP_PLATFORM_DIAG(x) do { } while(0)
#define LWIP_PLATFORM_ASSERT(x) m3_ip_assert(__FILE__,__LINE__)
#define LWIP_DECLARE_MEMORY_ALIGNED(name,size) uint8_t name[((size)+7u)&~7u] FTP_WORK __attribute__((aligned(8)))
