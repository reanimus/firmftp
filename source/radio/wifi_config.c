/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "radio.h"
#include "legacy_config.h"
#include <string.h>

static bool eq(const char *p, size_t n, const char *s) {
  return strlen(s) == n && !memcmp(p, s, n);
}

static int hex(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

// Validate canonical UTF-8 without normalization; SSIDs are exact byte strings.
// Reject truncated sequences, overlong encodings, surrogates and >U+10FFFF.
static bool utf8(const char *data, size_t size) {
  const unsigned char *p = (const unsigned char *)data;
  for (size_t i = 0; i < size;) {
    unsigned c = p[i++], count, lo = 0x80, hi = 0xbf;
    if (c < 0x80) {
      continue;
    }
    if (c >= 0xc2 && c <= 0xdf) {
      count = 1;
    } else if (c >= 0xe0 && c <= 0xef) {
      count = 2;
      if (c == 0xe0) {
        lo = 0xa0;
      }
      if (c == 0xed) {
        hi = 0x9f;
      }
    } else if (c >= 0xf0 && c <= 0xf4) {
      count = 3;
      if (c == 0xf0) {
        lo = 0x90;
      }
      if (c == 0xf4) {
        hi = 0x8f;
      }
    } else {
      return false;
    }
    if (size - i < count || p[i] < lo || p[i] > hi) {
      return false;
    }
    ++i;
    while (--count) {
      c = p[i++];
      if (c < 0x80 || c > 0xbf) {
        return false;
      }
    }
  }
  return true;
}

static unsigned parse(const char *data,
                      size_t size,
                      WifiConfig *out,
                      const char *schema) {
  if (!out) {
    return LEGACY_CONFIG_VALUE;
  }
  memset(out, 0, sizeof(*out));
  WifiConfig parsed = {0};
  unsigned seen = 0;
  if (!data || !size || size > LEGACY_CONFIG_MAX) {
    return LEGACY_CONFIG_SIZE;
  }
  if (!utf8(data, size)) {
    return LEGACY_CONFIG_SYNTAX;
  }
  for (size_t i = 0; i < size; ++i) {
    if ((unsigned char)data[i] == 127 ||
        ((unsigned char)data[i] < 32 && data[i] != '\r' && data[i] != '\n')) {
      return LEGACY_CONFIG_SYNTAX;
    }
  }
  for (size_t pos = 0; pos < size;) {
    size_t end = pos;
    while (end < size && data[end] != '\n') {
      ++end;
    }
    size_t n = end - pos;
    const char *line = data + pos;
    pos = end < size ? end + 1 : end;
    if (n && line[n - 1] == '\r') {
      --n;
    }
    if (!n || line[0] == '#') {
      continue;
    }
    if (n > 96) {
      return LEGACY_CONFIG_SIZE;
    }
    const char *split = memchr(line, '=', n);
    if (!split) {
      return LEGACY_CONFIG_SYNTAX;
    }
    size_t k = (size_t)(split - line), len = n - k - 1;
    const char *v = split + 1;
    unsigned bit;
    if (eq(line, k, "schema")) {
      bit = 1;
      if (!eq(v, len, schema)) {
        return LEGACY_CONFIG_VALUE;
      }
    } else if (eq(line, k, "export_root")) {
      bit = 2;
      if (!eq(v, len, DEFAULT_EXPORT_ROOT)) {
        return LEGACY_CONFIG_VALUE;
      }
    } else if (eq(line, k, "firmware_profile")) {
      bit = 4;
      if (!eq(v, len, "ar6014-nwm-11264")) {
        return LEGACY_CONFIG_VALUE;
      }
    } else if (eq(line, k, "allow_log_write")) {
      bit = 8;
      if (!eq(v, len, "0") && !eq(v, len, "1")) {
        return LEGACY_CONFIG_VALUE;
      }
      parsed.allow_log_write = v[0] == '1';
    } else if (!strcmp(schema, "m3-preflight-v1") && eq(line, k, "wifi_auth")) {
      bit = 32;
      if (!eq(v, len, "passphrase") && !eq(v, len, "auth_file")) {
        return LEGACY_CONFIG_VALUE;
      }
      parsed.plaintext_credentials = eq(v, len, "passphrase");
    } else if (eq(line, k, "ssid")) {
      bit = 16; /* Same bit: duplicate or mixed representations fail closed. */
      if (len > 32 || memchr(v, '\r', len)) {
        return LEGACY_CONFIG_VALUE;
      }
      parsed.ssid_length = (uint8_t)len;
      memcpy(parsed.ssid, v, len); /* Spaces, #, = and UTF-8 stay literal. */
    } else if (eq(line, k, "scan_ssid_hex")) {
      bit = 16;
      if (len > 64 || len % 2) {
        return LEGACY_CONFIG_VALUE;
      }
      parsed.ssid_length = (uint8_t)(len / 2);
      for (size_t i = 0; i < len; i += 2) {
        int hi = hex(v[i]), lo = hex(v[i + 1]);
        if (hi < 0 || lo < 0) {
          return LEGACY_CONFIG_VALUE;
        }
        parsed.ssid[i / 2] = (uint8_t)(hi * 16 + lo);
      }
    } else {
      return LEGACY_CONFIG_KEY;
    }
    if (seen & bit) {
      return LEGACY_CONFIG_DUPLICATE;
    }
    seen |= bit;
  }
  if ((seen & 7) != 7) {
    return LEGACY_CONFIG_MISSING;
  }
  *out = parsed;
  return LEGACY_CONFIG_OK;
}

unsigned wifi_parse_scan_config(const char *data,
                                size_t size,
                                WifiConfig *out) {
  return parse(data, size, out, "m2-v1");
}

unsigned wifi_parse_optional_config(const char *data,
                                    size_t size,
                                    WifiConfig *out) {
  return parse(data, size, out, "m3-preflight-v1");
}

unsigned wifi_parse_config(const char *data, size_t size, WifiConfig *out) {
  unsigned e = parse(data, size, out, "m3-preflight-v1");
  if (!e && !out->ssid_length) {
    memset(out, 0, sizeof(*out));
    return LEGACY_CONFIG_MISSING;
  }
  return e;
}
