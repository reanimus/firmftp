/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Addresses are octets in wire order. A zero-initialized config selects DHCP.
typedef struct {
  bool manual;
  uint8_t address[4];
  uint8_t netmask[4];
  uint8_t gateway[4];
} NetIpConfig;

// Strict dotted decimal: four octets, no whitespace or leading zeroes.
bool net_ip_parse_address(const uint8_t *text, size_t length, uint8_t out[4]);

// Static Ethernet subnets require /1 through /30 and usable host addresses.
// Gateway must be a different host on that subnet, or zero for on-link only.
bool net_ip_config_valid(const NetIpConfig *config);
