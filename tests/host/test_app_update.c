/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_update.h"
#include "net_https.h"
#include "update_native.h"
#include "digest.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HttpsState https;
static void *download;
static size_t capacity, downloaded;
static bool storage_ready, path_pending, install_pending, reply_ready;
static uint32_t reply;
static const void *borrowed;
static unsigned requests, installs;
static uint32_t now;
static void poll(bool online, bool stopping) {
  app_update_poll(++now, online, stopping, 1800000000);
}
bool net_https_start(
    const char *url, void *output, size_t bytes, uint32_t ms, int64_t utc) {
  (void)ms;
  (void)utc;
  assert(strstr(url, "https://github.com/reanimus/firmftp/releases/"));
  download = output;
  capacity = bytes;
  https = HTTPS_RUNNING;
  ++requests;
  return true;
}
void net_https_cancel(void) {
  https = HTTPS_IDLE;
  download = NULL;
}
void net_https_poll(uint32_t ms, int64_t utc) {
  (void)ms;
  (void)utc;
}
HttpsState net_https_state(void) {
  return https;
}
size_t net_https_received(void) {
  return net_https_size();
}
size_t net_https_size(void) {
  return downloaded;
}
const char *net_https_error(void) {
  return "simulated connection failure";
}
bool update_path_submit_native(void) {
  if (!storage_ready) {
    return false;
  }
  path_pending = true;
  return true;
}
const char *update_path_native(void) {
  return "sdmc:/luma/payloads/current.firm";
}
bool update_result_native(uint32_t *code) {
  if (!reply_ready) {
    return false;
  }
  *code = reply;
  reply_ready = path_pending = install_pending = false;
  return true;
}
bool update_submit_native(const void *image,
                          size_t size,
                          const UpdateManifest *m,
                          bool fallback) {
  assert(fallback == !app_update_result()->path[0]);
  assert(size == m->size && update_image_valid(image, size, m));
  if (!storage_ready) {
    return false;
  }
  borrowed = image;
  install_pending = true;
  ++installs;
  return true;
}
static void word(uint8_t *p, uint32_t x) {
  for (unsigned i = 0; i < 4; ++i) {
    p[i] = x >> (8 * i);
  }
}
static uint32_t path_reply;
static void begin(void) {
  poll(true, false);
  app_update_check();
  poll(true, false);
  assert(app_update_result()->state == UPDATE_CHECKING);
  poll(true, false);
  assert(path_pending);
  reply = path_reply;
  reply_ready = true;
  poll(true, false);
  assert(https == HTTPS_RUNNING && capacity == UPDATE_MANIFEST_MAX);
}
static void offer(const char *version, const uint8_t *image, size_t size) {
  uint8_t hash[32];
  char hex[65];
  assert(sha256_hash(image, size, hash));
  for (unsigned i = 0; i < 32; ++i) {
    snprintf(hex + 2 * i, 3, "%02x", hash[i]);
  }
  downloaded = snprintf(
      download,
      capacity,
      "{\"schema\":1,\"version\":\"%s\",\"size\":%zu,\"sha256\":\"%s\"}",
      version,
      size,
      hex);
  https = HTTPS_DONE;
  poll(true, false);
}
int main(void) {
  uint8_t image[2560] = {0};
  memcpy(image, "FIRM", 4);
  uint32_t addresses[] = {0x08000040, 0x1ff89000, 0x1ff00000, 0x27f00000};
  word(image + 8, addresses[1]);
  word(image + 12, addresses[0]);
  for (unsigned i = 0; i < 4; ++i) {
    uint8_t *s = image + 64 + 48 * i;
    word(s, 512 + 512 * i);
    word(s + 4, addresses[i]);
    word(s + 8, 512);
    word(s + 12, 2);
    assert(sha256_hash(image + 512 + 512 * i, 512, s + 16));
  }
  for (unsigned i = 0; i < 50; ++i) {
    poll(true, false);
  }
  assert(!requests && !installs);
  storage_ready = true;
  begin();
  offer("0.0.1", image, sizeof(image));
  assert(app_update_result()->state == UPDATE_CURRENT && !installs);
  // The published version is reported for display, but cannot be installed.
  assert(!strcmp(app_update_result()->version, "0.0.1") &&
         !app_update_result()->can_install);
  begin();
  offer("99.0.0", image, sizeof(image));
  assert(app_update_result()->can_install && !installs);
  for (unsigned i = 0; i < 10; ++i) {
    poll(true, false);
  }
  assert(!installs);  // Confirmation is essential.
  app_update_cancel();
  poll(true, false);
  assert(app_update_result()->state == UPDATE_CANCELLED);
  path_reply = UPDATE_PATH_FALLBACK;
  begin();
  offer("99.0.0", image, sizeof(image));
  assert(app_update_result()->can_install && !app_update_result()->path[0]);
  assert(strstr(app_update_result()->message, "default Luma"));
  app_update_install();
  poll(true, false);
  assert(https == HTTPS_RUNNING);
  downloaded = sizeof(image) / 2;
  poll(true, false);
  assert(app_update_result()->received_bytes == sizeof(image) / 2 &&
         app_update_result()->total_bytes == sizeof(image));
  memcpy(download, image, sizeof(image));
  downloaded = sizeof(image);
  https = HTTPS_DONE;
  poll(true, false);
  assert(app_update_result()->state == UPDATE_WAIT_STORAGE);
  assert(!app_update_result()->total_bytes);
  storage_ready = false;
  poll(true, false);
  assert(!installs);
  poll(false, false);
  assert(app_update_result()->state == UPDATE_CANCELLED && !installs);
  storage_ready = true;
  begin();
  offer("99.0.0", image, sizeof(image));
  app_update_install();
  poll(true, false);
  memcpy(download, image, sizeof(image));
  ((uint8_t *)download)[2000] ^= 1;
  downloaded = sizeof(image);
  https = HTTPS_DONE;
  poll(true, false);
  assert(app_update_result()->state == UPDATE_FAILED && !installs);
  // Cancellation during the path IPC remains latched until the response drains.
  poll(true, false);
  app_update_check();
  poll(true, false);
  poll(true, false);
  assert(path_pending);
  unsigned prior = requests;
  app_update_cancel();
  poll(true, false);
  poll(true, false);
  reply_ready = true;
  poll(true, false);
  assert(app_update_result()->state == UPDATE_CANCELLED && requests == prior);
  begin();
  offer("99.0.0", image, sizeof(image));
  app_update_install();
  poll(true, false);
  memcpy(download, image, sizeof(image));
  downloaded = sizeof(image);
  https = HTTPS_DONE;
  poll(true, false);
  poll(true, false);
  assert(installs == 1 && install_pending &&
         !memcmp(borrowed, image, sizeof(image)));
  poll(false, true);
  poll(false, true);
  assert(install_pending &&
         !memcmp(borrowed, image, sizeof(image)));  // ASan catches early free.
  reply_ready = true;
  reply = 0;
  poll(false, true);
  assert(app_update_result()->state == UPDATE_INSTALLED &&
         !app_update_result()->can_check);
  puts(
      "Updater orchestration: explicit consent, cancellation, corrupt image, "
      "storage arbitration and shutdown ownership PASS");
}
