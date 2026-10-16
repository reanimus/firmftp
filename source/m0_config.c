/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "m0_config.h"
#include <string.h>

static bool equal(const char *p, size_t n, const char *s)
{ return strlen(s) == n && memcmp(p, s, n) == 0; }

unsigned m0_parse_config(const char *data, size_t size, M0Config *out)
{
    unsigned seen = 0;
    M0Config parsed = {false};
    out->allow_log_write = false;
    if (!data || !size || size > M0_CONFIG_MAX) return M0_CONFIG_SIZE;
    for (size_t i = 0; i < size; ++i)
        if ((unsigned char)data[i] > 126 ||
            ((unsigned char)data[i] < 32 && data[i] != '\n' && data[i] != '\r'))
            return M0_CONFIG_SYNTAX;
    for (size_t pos = 0; pos < size; ) {
        size_t end = pos;
        while (end < size && data[end] != '\n') ++end;
        size_t n = end - pos;
        if (n && data[pos + n - 1] == '\r') --n;
        const char *line = data + pos;
        pos = end < size ? end + 1 : end;
        if (!n || line[0] == '#') continue;
        if (n > 96) return M0_CONFIG_SIZE;
        const char *eq = memchr(line, '=', n);
        if (!eq) return M0_CONFIG_SYNTAX;
        size_t k = (size_t)(eq - line), v = n - k - 1;
        unsigned bit;
        if (equal(line, k, "schema")) {
            bit = 1;
            if (!equal(eq + 1, v, "m0-v1")) return M0_CONFIG_VALUE;
        } else if (equal(line, k, "export_root")) {
            bit = 2;
            if (!equal(eq + 1, v, M0_EXPORT_ROOT)) return M0_CONFIG_VALUE;
        } else if (equal(line, k, "allow_log_write")) {
            bit = 4;
            if (!equal(eq + 1, v, "0") && !equal(eq + 1, v, "1")) return M0_CONFIG_VALUE;
            parsed.allow_log_write = eq[1] == '1';
        } else return M0_CONFIG_KEY;
        if (seen & bit) return M0_CONFIG_DUPLICATE;
        seen |= bit;
    }
    if ((seen & 3) != 3) return M0_CONFIG_MISSING;
    *out = parsed;
    return M0_CONFIG_OK;
}

bool m0_fixture_valid(const uint8_t *data, size_t size)
{
    if (size != M0_FIXTURE_SIZE) return false;
    for (size_t i = 0; i < size; ++i)
        if (data[i] != (uint8_t)(i * 73u + 19u)) return false;
    return true;
}
