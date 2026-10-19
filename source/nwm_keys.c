/* SPDX-License-Identifier: GPL-3.0-or-later */
// GodMode9 AesKeyInfo layout; see docs/FIRMWARE.md for the pinned source.
#include "nwm.h"
#include <string.h>

bool nwm_key_path_valid(const char *path, size_t length) {
  if (!path || length < 5 || length >= NWM_KEYS_PATH_MAX ||
      memcmp(path, "sd:/", 4)) {
    return false;
  }
  size_t start = 4;
  for (size_t at = start; at <= length; ++at) {
    if (at == length || path[at] == '/') {
      size_t component = at - start;
      if (!component || (component == 1 && path[start] == '.') ||
          (component == 2 && !memcmp(path + start, "..", 2)) ||
          path[at - 1] == '.' || path[at - 1] == ' ') {
        return false;
      }
      start = at + 1;
    } else if ((unsigned char)path[at] < 32 || (unsigned char)path[at] > 126 ||
               strchr(":\\*?\"<>|", path[at])) {
      return false;
    }
  }
  return true;
}

NwmError nwm_keydb(const uint8_t *data,
                   size_t size,
                   unsigned unit,
                   const uint8_t *selected[7]) {
  // Slots 04/05: X, Y, normal. Slot 2C: X only (NCCH supplies its own Y).
  // Output points into the caller's private buffer; never copies key bytes.
  memset(selected, 0, 7 * sizeof(*selected));
  if (!data || !size || size > NWM_KEYDB_MAX || size % 32 ||
      (unit != 1 && unit != 2)) {
    return NWM_KEYDB;
  }
  const uint8_t *found[7] = {0};
  for (size_t offset = 0; offset < size; offset += 32) {
    const uint8_t *record = data + offset;
    unsigned slot = record[0], type = record[1];
    if (slot >= 64 ||
        (type != 'X' && type != 'Y' && type != 'N' && type != 'I') ||
        record[14] > 2) {
      return NWM_KEYDB;
    }
    if (record[2] || (record[14] && record[14] != unit) || type == 'I') {
      continue;
    }
    unsigned index;
    if (slot == 4 || slot == 5) {
      index = (slot - 4) * 3 + (type == 'X' ? 0 : type == 'Y' ? 1 : 2);
    } else if (slot == 0x2c && type == 'X') {
      index = 6;
    } else {
      continue;
    }
    if (record[15]) {
      return NWM_KEYDB_ENCRYPTED;
    }
    if (found[index]) {
      return NWM_AMBIGUOUS;
    }
    found[index] = record + 16;
  }
  memcpy(selected, found, sizeof(found));
  return NWM_OK;
}
