/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#define LEGACY_CONFIG_MAX 512u
#define DEFAULT_EXPORT_ROOT "sd:/ftp/"
#define LEGACY_FIXTURE_SIZE 513u
typedef struct {
  bool allow_log_write;
} LegacyBaseConfig;

enum {
  LEGACY_CONFIG_OK,
  LEGACY_CONFIG_SIZE,
  LEGACY_CONFIG_SYNTAX,
  LEGACY_CONFIG_KEY,
  LEGACY_CONFIG_VALUE,
  LEGACY_CONFIG_DUPLICATE,
  LEGACY_CONFIG_MISSING
};

// Complete bounded file, not NUL terminated. No input is included in errors.
unsigned legacy_base_parse_config(const char *data,
                                  size_t size,
                                  LegacyBaseConfig *out);
bool legacy_fixture_valid(const uint8_t *data, size_t size);
static inline bool platform_expired(uint32_t now,
                                    uint32_t start,
                                    uint32_t duration) {
  return (uint32_t)(now - start) >= duration;
}
