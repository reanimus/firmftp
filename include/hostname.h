/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <string.h>

// One ASCII DNS label, shared by INI parsing and the settings editor.
static inline bool hostname_valid(const char *name) {
  if (!name) {
    return false;
  }
  size_t length = strlen(name);
  if (!length || length > 63 || name[0] == '-' || name[length - 1] == '-') {
    return false;
  }
  for (size_t i = 0; i < length; ++i) {
    unsigned char c = (unsigned char)name[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-')) {
      return false;
    }
  }
  return true;
}
