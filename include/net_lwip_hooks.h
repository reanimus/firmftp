/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "lwip/ip_addr.h"
u32_t net_tcp_isn(const ip_addr_t *,u16_t,const ip_addr_t *,u16_t);
