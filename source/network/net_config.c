/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "net_config.h"
#include <string.h>

bool net_ip_parse_address(const uint8_t *text, size_t length, uint8_t out[4]) {
  if (!text || !out || length < 7 || length > 15) {
    return false;
  }
  uint8_t octets[4];
  size_t position = 0;
  for (unsigned index = 0; index < 4; ++index) {
    size_t start = position;
    unsigned value = 0;
    while (position < length && text[position] >= '0' &&
           text[position] <= '9') {
      value = value * 10 + text[position++] - '0';
      if (value > 255 || position - start > 3) {
        return false;
      }
    }
    if (position == start || (position - start > 1 && text[start] == '0')) {
      return false;
    }
    octets[index] = (uint8_t)value;
    if (index < 3 && (position == length || text[position++] != '.')) {
      return false;
    }
  }
  if (position != length) {
    return false;
  }
  memcpy(out, octets, sizeof(octets));
  return true;
}

static uint32_t address_value(const uint8_t octets[4]) {
  return (uint32_t)octets[0] << 24 | (uint32_t)octets[1] << 16 |
         (uint32_t)octets[2] << 8 | octets[3];
}

static bool usable_host(uint32_t address, uint32_t host_mask) {
  unsigned first_octet = address >> 24;
  uint32_t host = address & host_mask;
  return first_octet > 0 && first_octet != 127 && first_octet < 224 &&
         host != 0 && host != host_mask;
}

bool net_ip_config_valid(const NetIpConfig *config) {
  if (!config) {
    return false;
  }
  uint32_t address = address_value(config->address);
  uint32_t mask = address_value(config->netmask);
  uint32_t gateway = address_value(config->gateway);
  if (!config->manual) {
    return !address && !mask && !gateway;
  }
  uint32_t host_mask = ~mask;
  if (!mask || host_mask < 3 || (host_mask & (host_mask + 1)) ||
      !usable_host(address, host_mask)) {
    return false;
  }
  return !gateway || (usable_host(gateway, host_mask) && gateway != address &&
                      (gateway & mask) == (address & mask));
}
