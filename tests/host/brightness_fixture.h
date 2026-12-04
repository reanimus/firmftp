/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "brightness.h"
#include <string.h>
static uint8_t hwcal[BRIGHTNESS_HWCAL_SIZE];
static void put16(uint8_t *p, uint16_t value) {
  p[0] = value;
  p[1] = value >> 8;
}
static void put32(uint8_t *p, uint32_t value) {
  put16(p, value);
  put16(p + 2, value >> 16);
}
static void seal(void) {
  uint8_t *p = hwcal + BRIGHTNESS_CAL_OFFSET;
  uint16_t crc = 0x55aa;
  for (unsigned i = 0; i < 56; ++i) {
    crc ^= p[i];
    for (unsigned bit = 0; bit < 8; ++bit) {
      crc = (crc & 1) ? (crc >> 1) ^ 0xa001 : crc >> 1;
    }
  }
  put16(p + 56, crc);
}
static void coefficient(unsigned index, float value) {
  uint32_t bits;
  memcpy(&bits, &value, 4);
  put32(hwcal + BRIGHTNESS_CAL_OFFSET + index * 4, bits);
}
static void calibration_fixture(void) {
  memset(hwcal, 0, sizeof(hwcal));
  put32(hwcal, 0x4c414343);
  put32(hwcal + 8, 0x7d0);
  hwcal[13] = 18;
  put16(hwcal + 14, 1 << 12);
  uint8_t *p = hwcal + BRIGHTNESS_CAL_OFFSET;
  p[36] = 5;
  for (unsigned i = 0; i < 7; ++i) {
    put16(p + 38 + i * 2, 16 + i * 24);
  }
  put16(p + 52, 512);
  put16(p + 54, 13);
  for (unsigned panel = 0; panel < 3; ++panel) {
    coefficient(panel * 3 + 1, 1.5f);
  }
  seal();
}
