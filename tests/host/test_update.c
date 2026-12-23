/* SPDX-License-Identifier: GPL-3.0-only */
#include "update.h"
#include "update_http.h"
#include "digest.h"
#include "net_https.h"
#include "release_version.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Independent day count for the compiled release date.
static void clock_floor_test(void) {
  static const unsigned month_days[] = {
      31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  unsigned year, month, day;
  assert(sscanf(FIRMFTP_RELEASE_DATE, "%4u-%2u-%2u", &year, &month, &day) == 3);
  int64_t days = 0;
  for (unsigned y = 1970; y < year; ++y) {
    days += (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365;
  }
  bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  for (unsigned m = 1; m < month; ++m) {
    days += month_days[m - 1] + (m == 2 && leap ? 1 : 0);
  }
  days += day - 1;
  int64_t floor = update_clock_floor();
  assert(floor == (days - 1) * 86400);
  // Never weaker than the fixed 2026-01-01 floor that preceded it, and a
  // floor in the future would refuse every correct clock.
  assert(floor >= 1767225600 && floor < (int64_t)time(NULL));
}

static void word(uint8_t *out, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    out[i] = value >> (8 * i);
  }
}
static void firm(uint8_t bytes[2560], UpdateManifest *m) {
  memset(bytes, 0, 2560);
  memcpy(bytes, "FIRM", 4);
  uint32_t address[] = {0x08000040, 0x1ff89000, 0x1ff00000, 0x27f00000};
  word(bytes + 8, address[1]);
  word(bytes + 12, address[0]);
  for (unsigned i = 0; i < 4; ++i) {
    uint8_t *section = bytes + 64 + 48 * i;
    word(section, 512 + 512 * i);
    word(section + 4, address[i]);
    word(section + 8, 512);
    word(section + 12, 2);
    memset(bytes + 512 + 512 * i, i, 512);
    assert(sha256_hash(bytes + 512 + 512 * i, 512, section + 16));
  }
  m->size = 2560;
  strcpy(m->version, "2.0.0");
  assert(sha256_hash(bytes, 2560, m->sha256));
}
static bool image_result(uint8_t *bytes, size_t size) {
  UpdateManifest manifest = {.size = (uint32_t)size};
  assert(sha256_hash(bytes, size, manifest.sha256));
  return update_image_valid(bytes, size, &manifest);
}
static void layout_test(void) {
  uint8_t bytes[4097] = {0};
  UpdateManifest manifest;
  // Each boundary is the start of a 512-byte section. These include RAM used
  // by today's heap/stacks: the next payload owns its own layout after reboot.
  static const uint32_t accepted[] = {0x08000000,
                                      0x080ffe00,
                                      0x18000000,
                                      0x185ffe00,
                                      0x1ff00000,
                                      0x1ffffa00,
                                      0x20000000,
                                      0x20000dfc,
                                      0x20001a04,
                                      0x20200000,
                                      0x27c00000,
                                      0x27e01000,
                                      0x27effe00,
                                      0x27fffe00};
  static const uint32_t rejected[] = {0x07fffffc,
                                      0x080ffe04,
                                      0x08100000,
                                      0x17fffffc,
                                      0x185ffe04,
                                      0x18600000,
                                      0x1feffffc,
                                      0x1ffffa04,
                                      0x1ffffc00,
                                      0x28000000,
                                      0x27fffe04,
                                      0xffffff00,
                                      0x18000001,
                                      0x18000002,
                                      0x20000e00,
                                      0x20001000,
                                      0x20001800,
                                      0x20001a00};
  for (unsigned i = 0; i < sizeof(accepted) / sizeof(*accepted); ++i) {
    firm(bytes, &manifest);
    word(bytes + 64 + 48 * 3 + 4, accepted[i]);
    assert(image_result(bytes, 2560));
  }
  for (unsigned i = 0; i < sizeof(rejected) / sizeof(*rejected); ++i) {
    firm(bytes, &manifest);
    word(bytes + 64 + 48 * 3 + 4, rejected[i]);
    assert(!image_result(bytes, 2560));
  }
  // Section order is independent of file offsets and CPU entrypoints.
  firm(bytes, &manifest);
  uint8_t section[48];
  memcpy(section, bytes + 64, 48);
  memcpy(bytes + 64, bytes + 64 + 48 * 3, 48);
  memcpy(bytes + 64 + 48 * 3, section, 48);
  assert(image_result(bytes, 2560));
  // Luma permits shared source ranges and overlapping destination sections.
  memcpy(bytes + 64, bytes + 64 + 48 * 2, 48);
  assert(image_result(bytes, 2560));
  // One populated slot, optional ARM11, Thumb entry, ignored copy-method word.
  firm(bytes, &manifest);
  memset(bytes + 64 + 48, 0xff, 48 * 3);
  for (unsigned i = 1; i < 4; ++i) {
    word(bytes + 64 + 48 * i + 8, 0);
  }
  word(bytes + 8, 0);
  word(bytes + 12, 0x18000001);
  word(bytes + 64 + 4, 0x18000000);
  word(bytes + 64 + 12, UINT32_MAX);
  assert(image_result(bytes, 1024));
  // Gaps and trailing bytes do not change load validity; whole-file hashes
  // still authenticate them. Luma does not require overall file alignment.
  memcpy(bytes + 3072, bytes + 512, 512);
  word(bytes + 64, 3072);
  assert(image_result(bytes, sizeof(bytes)));
  word(bytes + 8, 0x180001ff);
  assert(image_result(bytes, sizeof(bytes)));
  word(bytes + 8, 0x18000200);
  assert(!image_result(bytes, sizeof(bytes)));
  word(bytes + 8, 0);
  word(bytes + 12, 0x18000200);
  assert(!image_result(bytes, sizeof(bytes)));
  word(bytes + 12, 0x18000001);
  const uint32_t offsets[] = {0, 511, 513, 4096, 0xfffffe00};
  for (unsigned i = 0; i < sizeof(offsets) / sizeof(*offsets); ++i) {
    word(bytes + 64, offsets[i]);
    assert(!image_result(bytes, sizeof(bytes)));
  }
  word(bytes + 64, 3072);
  word(bytes + 64 + 8, 511);
  assert(!image_result(bytes, sizeof(bytes)));
  word(bytes + 64 + 8, 0xfffffe00);
  assert(!image_result(bytes, sizeof(bytes)));
  word(bytes + 64 + 8, 0);
  assert(!image_result(bytes, sizeof(bytes)));
  assert(!image_result(bytes, 512));
}
static void manifest_test(void) {
  UpdateVersion a, b;
  assert(update_version_parse("1.10.0", &a) &&
         update_version_parse("1.9.999", &b) &&
         update_version_compare(&a, &b) > 0);
  const char *bad[] = {"",
                       "01.2.3",
                       "1.02.3",
                       "1.2",
                       "1.2.3.4",
                       "1.2.3-rc1",
                       "4294967296.0.0",
                       "1.-1.0",
                       "v1.2.3"};
  for (unsigned i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
    assert(!update_version_parse(bad[i], &a));
  }
  const char *json =
      "{\"schema\":1,\"version\":\"1.2.3\",\"size\":512,\"sha256\":"
      "\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}";
  UpdateManifest m;
  assert(update_manifest_parse(json, strlen(json), &m));
  assert(m.size == 512 && m.sha256[1] == 0x23);
  for (size_t i = 0; i < strlen(json); ++i) {
    assert(!update_manifest_parse(json, i, &m));
  }
  char mutation[1024];
  for (unsigned i = 0; i < 20000; ++i) {
    strcpy(mutation, json);
    mutation[rand() % strlen(json)] = (char)rand();
    (void)update_manifest_parse(mutation, strlen(json), &m);
  }
  assert(!update_manifest_parse("{\"schema\":1,\"schema\":1}", 23, &m));
  char path[256];
  assert(update_launch_path("sdmc:/luma/payloads/app.firm", 29, path));
  assert(update_launch_path("sd:/app.firm", sizeof("sd:/app.firm"), path) &&
         !strcmp(path, "sdmc:/app.firm"));
  const char *paths[] = {"nand:/boot.firm",
                         "0:/boot.firm",
                         "/x.firm",
                         "sd:/../x.firm",
                         "sd:/a//b.firm",
                         "sd:/x /a.firm",
                         "sd:/x\\a.firm",
                         "sd:/x:firm",
                         "sd:/x.firm."};
  for (unsigned i = 0; i < sizeof(paths) / sizeof(*paths); ++i) {
    assert(!update_launch_path(paths[i], strlen(paths[i]) + 1, path) &&
           !path[0]);
  }
  assert(!update_launch_path("sd:/app.firm", 11, path));
  uint8_t bytes[2560];
  firm(bytes, &m);
  assert(update_image_valid(bytes, sizeof(bytes), &m));
  bytes[1000] ^= 1;
  assert(!update_image_valid(bytes, sizeof(bytes), &m));
  assert(sha256_hash(bytes, sizeof(bytes), m.sha256));
  assert(!update_image_valid(bytes, sizeof(bytes), &m));
  firm(bytes, &m);
  word(bytes + 64 + 48, 512);
  assert(sha256_hash(bytes, sizeof(bytes), m.sha256));
  assert(!update_image_valid(bytes, sizeof(bytes), &m));
  firm(bytes, &m);
  word(bytes + 12, 0);
  assert(sha256_hash(bytes, sizeof(bytes), m.sha256));
  assert(!update_image_valid(bytes, sizeof(bytes), &m));
}
static void http_test(void) {
  char host[64], path[UPDATE_URL_MAX];
  assert(
      update_https_url("https://github.com/reanimus/firmftp/releases/latest/"
                       "download/update.json",
                       host,
                       path));
  const char *bad[] = {"http://github.com/a",
                       "https://github.com.evil/a",
                       "https://user@github.com/a",
                       "https://github.com:443/a",
                       "https://github.com/a\r\nBad: x",
                       "https://github.com/a#b",
                       "https://release-assets.githubusercontent.com.evil/a"};
  for (unsigned i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
    assert(!update_https_url(bad[i], host, path));
  }
  const char *responses[] = {
      "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello",
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: "
      "chunked\r\n\r\n2\r\nhe\r\n3\r\nllo\r\n0\r\n\r\n"};
  UpdateHttp *r = malloc(sizeof(*r));
  uint8_t body[32];
  for (unsigned j = 0; j < 2; ++j) {
    size_t size = strlen(responses[j]);
    for (size_t split = 1; split < size; ++split) {
      update_http_init(r, body, sizeof(body));
      assert(update_http_feed(r, responses[j], split));
      assert(update_http_feed(r, responses[j] + split, size - split));
      assert(r->complete && r->size == 5 && !memcmp(body, "hello", 5));
    }
    update_http_init(r, body, sizeof(body));
    for (size_t i = 0; i < size; ++i) {
      assert(update_http_feed(r, responses[j] + i, 1));
    }
    assert(r->complete);
  }
  const char *invalid[] = {
      "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Length: 5\r\n\r\nhello",
      "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nTransfer-Encoding: "
      "chunked\r\n\r\nhello",
      "HTTP/1.1 200 OK\r\nContent-Length: 999999999999999999999999999\r\n\r\n",
      "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Encoding: "
      "gzip\r\n\r\nhello",
      "HTTP/1.1 200 OK\r\nContent-Length: 40\r\n\r\n",
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: "
      "chunked\r\n\r\nfffffffffffffffffff\r\n",
      "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhelloextra",
      "HTTP/1.1 200 OK\r\n\r\nhello"};
  for (unsigned i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
    update_http_init(r, body, sizeof(body));
    assert(!update_http_feed(r, invalid[i], strlen(invalid[i])) && r->failed);
  }
  update_http_init(r, body, sizeof(body));
  const char *redirect =
      "HTTP/1.1 302 Found\r\nLocation: "
      "https://release-assets.githubusercontent.com/"
      "path?token=123\r\nContent-Length: 0\r\n\r\n";
  assert(update_http_feed(r, redirect, strlen(redirect)) && r->redirect &&
         r->complete);
  free(r);
}
int main(int argc, char **argv) {
  clock_floor_test();
  // Optional post-build check of the actual packaged layout with the same
  // validator used on both CPUs; normal host regressions need no native image.
  for (int index = 1; index < argc; ++index) {
    FILE *file = fopen(argv[index], "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long size = ftell(file);
    assert(size >= 512 && size <= UPDATE_IMAGE_MAX &&
           !fseek(file, 0, SEEK_SET));
    uint8_t *image = malloc((size_t)size);
    assert(image && fread(image, 1, size, file) == (size_t)size);
    assert(!fclose(file));
    UpdateManifest manifest = {.size = (uint32_t)size};
    assert(sha256_hash(image, size, manifest.sha256));
    assert(update_image_valid(image, size, &manifest));
    free(image);
    printf("Native FIRM accepted by updater: %s\n", argv[index]);
  }
  layout_test();
  manifest_test();
  http_test();
  puts(
      "Updater: versions, manifest mutations, paths, FIRM hashes and "
      "fragmented HTTP PASS");
}
