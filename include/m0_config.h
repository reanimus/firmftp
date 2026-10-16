/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#define M0_CONFIG_MAX 512u
#define M0_EXPORT_ROOT "sd:/ftp/"
#define M0_FIXTURE_SIZE 513u
typedef struct { bool allow_log_write; } M0Config;
enum { M0_CONFIG_OK, M0_CONFIG_SIZE, M0_CONFIG_SYNTAX, M0_CONFIG_KEY,
       M0_CONFIG_VALUE, M0_CONFIG_DUPLICATE, M0_CONFIG_MISSING };
/* Complete bounded file, not NUL terminated. No input is included in errors. */
unsigned m0_parse_config(const char *data, size_t size, M0Config *out);
bool m0_fixture_valid(const uint8_t *data, size_t size);
static inline bool m0_expired(uint32_t now, uint32_t start, uint32_t duration)
{ return (uint32_t)(now - start) >= duration; }
