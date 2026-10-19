/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "lwip/ip_addr.h"

u32_t net_tcp_isn(const ip_addr_t *local,
                  u16_t lp,
                  const ip_addr_t *remote,
                  u16_t rp);
