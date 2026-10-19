/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "radio.h"
#include "legacy_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char base[] =
    "schema=m3-preflight-v1\nexport_root=sd:/ftp/"
    "\nfirmware_profile=ar6014-nwm-11264\n";
static bool zero(const WifiConfig *c) {
  WifiConfig empty = {0};
  return !memcmp(c, &empty, sizeof(empty));
}

static void check(const char *suffix, const void *want, size_t n) {
  char input[513];
  int size = snprintf(input, sizeof(input), "%s%s", base, suffix);
  assert(size > 0 && (size_t)size < sizeof(input));
  WifiConfig c;
  memset(&c, 0xff, sizeof(c));
  unsigned e = wifi_parse_config(input, (size_t)size, &c);
  if (want) {
    assert(!e && c.ssid_length == n && !memcmp(c.ssid, want, n));
  } else {
    assert(e && zero(&c));
  }
}

int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--parse-public-fixture")) {
    // Host-only parser adapter for synthetic fixtures; never linked on ARM.
    char b[513];
    size_t n = fread(b, 1, sizeof(b), stdin);
    assert(!ferror(stdin));
    WifiConfig c;
    unsigned e = wifi_parse_config(b, n, &c);
    if (e) {
      assert(zero(&c));
      putchar(1);
    } else {
      putchar(0);
      putchar(c.allow_log_write);
      putchar(c.plaintext_credentials);
      putchar(c.ssid_length);
      assert(fwrite(c.ssid, 1, c.ssid_length, stdout) == c.ssid_length);
    }
    return 0;
  }
  assert(argc == 1);
  check("ssid=IEEE\n", "IEEE", 4);
  check("ssid= leading #=\\\" trailing \r\n", " leading #=\\\" trailing ", 23);
  check(
      "ssid=Caf\xc3\xa9 \xf0\x9f\x8e\xae", "Caf\xc3\xa9 \xf0\x9f\x8e\xae", 10);
  check("ssid=01234567890123456789012345678901\n",
        "01234567890123456789012345678901",
        32);
  check("scan_ssid_hex=00ff0a7f\n", "\x00\xff\x0a\x7f", 4);
  check("ssid=\n", NULL, 0);
  check("ssid=012345678901234567890123456789012\n", NULL, 0);
  check("ssid=first\nssid=second\n", NULL, 0);
  check("ssid=IEEE\nscan_ssid_hex=49454545\n", NULL, 0);
  check("scan_ssid_hex=\nssid=IEEE\n", NULL, 0);
  check("ssid=a\rb\n", NULL, 0);
  check("ssid=a\tb\n", NULL, 0);
  check("ssid=\x7f\n", NULL, 0);
  const char *invalid[] = {"\x80",
                           "\xc0\x80",
                           "\xc1\xbf",
                           "\xc2",
                           "\xe0\x80\x80",
                           "\xed\xa0\x80",
                           "\xf0\x80\x80\x80",
                           "\xf4\x90\x80\x80",
                           "\xf5\x80\x80\x80",
                           "\xff"};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
    char suffix[64];
    snprintf(suffix, sizeof(suffix), "ssid=%s\n", invalid[i]);
    check(suffix, NULL, 0);
  }
  // Structured fuzz reaches the value/UTF-8 paths, rather than only headers.
  uint32_t rng = 0x551du;
  for (unsigned t = 0; t < 10000; ++t) {
    char b[160];
    size_t n = sizeof(base) - 1;
    memcpy(b, base, n);
    memcpy(b + n, "ssid=", 5);
    n += 5;
    for (unsigned i = 0; i < t % 66; ++i) {
      rng = rng * 1664525u + 1013904223u;
      b[n++] = (char)(rng >> 24);
    }
    WifiConfig c;
    unsigned e = wifi_parse_config(b, n, &c);
    if (e) {
      assert(zero(&c));
    } else {
      assert(c.ssid_length > 0 && c.ssid_length <= 32);
    }
  }
  puts(
      "PASS literal UTF-8/hex SSID bounds, duplicate rejection and 10000 "
      "structured fuzz cases");
}
