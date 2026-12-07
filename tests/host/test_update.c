/* SPDX-License-Identifier: GPL-3.0-only */
#include "update.h"
#include "update_http.h"
#include "digest.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
static void fcram_image_test(void) {
  uint8_t bytes[2560];
  UpdateManifest manifest;
  firm(bytes, &manifest);
  const uint32_t addresses[] = {
      0x27c00000, 0x27dffe00, 0x27e00000, 0x27e01000, 0x27effe00};
  for (unsigned i = 0; i < sizeof(addresses) / sizeof(addresses[0]); ++i) {
    word(bytes + 64 + 48 * 3 + 4, addresses[i]);
    assert(sha256_hash(bytes, sizeof(bytes), manifest.sha256));
    assert(update_image_valid(bytes, sizeof(bytes), &manifest) == (i < 2));
  }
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
  fcram_image_test();
  manifest_test();
  http_test();
  puts(
      "Updater: versions, manifest mutations, paths, FIRM hashes and "
      "fragmented HTTP PASS");
}
