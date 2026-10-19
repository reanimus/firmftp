/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "legacy_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void reject(const char *s) {
  LegacyBaseConfig c = {true};
  assert(legacy_base_parse_config(s, strlen(s), &c) != LEGACY_CONFIG_OK);
  assert(!c.allow_log_write);
}

int main(void) {
  LegacyBaseConfig c;
  const char *valid = "schema=m0-v1\nexport_root=sd:/ftp/\n";
  assert(legacy_base_parse_config(valid, strlen(valid), &c) == 0 &&
         !c.allow_log_write);
  const char *crlf =
      "# "
      "diagnostic\r\nschema=m0-v1\r\nexport_root=sd:/ftp/"
      "\r\nallow_log_write=1\r\n";
  assert(legacy_base_parse_config(crlf, strlen(crlf), &c) == 0 &&
         c.allow_log_write);
  const char *last = "schema=m0-v1\nexport_root=sd:/ftp/\nallow_log_write=0";
  assert(legacy_base_parse_config(last, strlen(last), &c) == 0 &&
         !c.allow_log_write);
  reject("");
  reject("schema=m0-v1\n");
  reject("export_root=sd:/ftp/\n");
  reject("schema=m0-v2\nexport_root=sd:/ftp/\n");
  reject("schema=m0-v1\nexport_root=sd:/\n");
  reject("schema=m0-v1\nexport_root=sd:/ftp/../\n");
  reject("schema=m0-v1\nexport_root=sd:/FTP/\n");
  reject("schema=m0-v1\nexport_root=sd:/ftp/\nallow_log_write=yes\n");
  reject(
      "schema=m0-v1\nexport_root=sd:/ftp/"
      "\nallow_log_write=1\nallow_log_write=0\n");
  reject("schema=m0-v1\nexport_root=sd:/ftp/\npassword=secret\n");
  reject("schema=m0-v1\nexport_root=sd:/ftp/\n\x1b[2J\n");
  reject("schema=m0-v1\nexport_root=sd:/ftp/\nallow_log_write=1\nunknown=1\n");
  char huge[514];
  memset(huge, 'x', sizeof(huge));
  assert(legacy_base_parse_config(huge, sizeof(huge), &c) ==
         LEGACY_CONFIG_SIZE);
  char nul[] = "schema=m0-v1\nexport_root=sd:/ftp/\0\n";
  assert(legacy_base_parse_config(nul, sizeof(nul) - 1, &c) ==
         LEGACY_CONFIG_SYNTAX);
  uint8_t fixture[514];
  for (size_t i = 0; i < sizeof(fixture); ++i) {
    fixture[i] = (uint8_t)(i * 73u + 19u);
  }
  assert(legacy_fixture_valid(fixture, 513));
  assert(!legacy_fixture_valid(fixture, 512));
  assert(!legacy_fixture_valid(fixture, 514));
  fixture[512] ^= 1;
  assert(!legacy_fixture_valid(fixture, 513));
  assert(!platform_expired(0xfffffff5u, 0xfffffff0u, 32));
  assert(!platform_expired(0x0fu, 0xfffffff0u, 32));
  assert(platform_expired(0x10u, 0xfffffff0u, 32));
  assert(platform_expired(0x11u, 0xfffffff0u, 32));
  // Deterministic bounded fuzz under ASan/UBSan, includes all input lengths.
  uint32_t rng = 0x3d5u;
  for (unsigned t = 0; t < 20000; ++t) {
    size_t n = t % sizeof(huge);
    for (size_t i = 0; i < n; ++i) {
      rng = rng * 1664525u + 1013904223u;
      huge[i] = (char)(rng >> 24);
    }
    c.allow_log_write = true;
    unsigned res = legacy_base_parse_config(huge, n, &c);
    if (res) {
      assert(!c.allow_log_write);
    }
  }
  puts("PASS config, fixture, wrap-safe deadlines, 20000 parser fuzz cases");
}
