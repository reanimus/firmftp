/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_update.h"
#include "net_https.h"
#include "update_native.h"
#include "release_version.h"
#include "ftp_memory.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static FTP_WORK AppUpdateResult result;
static FTP_WORK UpdateManifest manifest;
static FTP_WORK char manifest_bytes[UPDATE_MANIFEST_MAX];
static void *image;
static uint32_t clock_ms, waiting_since;
static int64_t clock_utc;
static bool check_requested, install_requested, cancel_requested, path_pending;
static bool network_ready, cancel_waiting;
static void finish(AppUpdateState state, const char *message) {
  net_https_cancel();
  free(image);
  image = NULL;
  result.state = state;
  result.can_install = false;
  snprintf(result.message, sizeof(result.message), "%s", message);
}
void app_update_check(void) {
  check_requested = result.can_check;
}
void app_update_install(void) {
  install_requested = result.can_install;
}
void app_update_cancel(void) {
  cancel_requested = true;
}
const AppUpdateResult *app_update_result(void) {
  return &result;
}

void app_update_poll(uint32_t now, bool connected, bool stopping, int64_t utc) {
  clock_ms = now;
  clock_utc = utc;
  network_ready = connected && !stopping;
  bool cancel = stopping || cancel_requested || !connected;
  if (path_pending && cancel) {
    cancel_waiting = true;
  }
  bool active = result.state == UPDATE_CHECKING ||
                result.state == UPDATE_DOWNLOADING ||
                result.state == UPDATE_WAIT_STORAGE;
  // Once submitted, storage and its buffer live until the owner replies. A
  // shutdown cancels network work but never abandons an accepted SD command.
  if (result.state == UPDATE_INSTALLING) {
    uint32_t code;
    if (update_result_native(&code)) {
      if (code) {
        char message[128];
        snprintf(message,
                 sizeof(message),
                 "Could not install (storage %lu). Keep any "
                 ".update-tmp/.update-bak files for recovery.",
                 (unsigned long)code);
        finish(UPDATE_FAILED, message);
      } else {
        finish(UPDATE_INSTALLED,
               "Update installed. Power off, then launch firmftp again.");
      }
    }
  } else if (path_pending) {
    uint32_t code;
    if (update_result_native(&code)) {
      path_pending = false;
      snprintf(result.path,
               sizeof(result.path),
               "%s",
               code ? "" : update_path_native());
      if (cancel || cancel_waiting) {
        cancel_waiting = false;
        finish(UPDATE_CANCELLED, "Update check cancelled");
      } else if (code && code != UPDATE_PATH_FALLBACK) {
        finish(UPDATE_FAILED, "Could not inspect the update destination");
      } else if (!net_https_start(UPDATE_MANIFEST_URL,
                                  manifest_bytes,
                                  sizeof(manifest_bytes),
                                  clock_ms,
                                  clock_utc)) {
        finish(UPDATE_FAILED,
               "Could not start HTTPS; sync the clock and retry");
      }
    }
  } else if (cancel && (active || result.state == UPDATE_AVAILABLE)) {
    finish(UPDATE_CANCELLED, "Update cancelled");
  } else if (check_requested && network_ready && result.can_check) {
    memset(&manifest, 0, sizeof(manifest));
    result.state = UPDATE_CHECKING;
    result.can_install = false;
    result.version[0] = result.path[0] = 0;
    snprintf(result.message, sizeof(result.message), "Checking for updates...");
    waiting_since = now;
    // Destination inspection waits for existing storage jobs.
  } else if (result.state == UPDATE_CHECKING &&
             net_https_state() == HTTPS_IDLE) {
    path_pending = update_path_submit_native();
    if (!path_pending && (uint32_t)(now - waiting_since) > 30000) {
      finish(UPDATE_FAILED, "Storage is busy; try again when transfers finish");
    }
  } else if (install_requested && network_ready && result.can_install) {
    image = aligned_alloc(32, manifest.size);
    char url[256];
    snprintf(url,
             sizeof(url),
             "https://github.com/reanimus/firmftp/releases/download/v%s/"
             "firmftp-v%s.firm",
             manifest.version,
             manifest.version);
    result.can_install = false;
    if (!image || !net_https_start(url, image, manifest.size, now, utc)) {
      finish(UPDATE_FAILED, "Could not start update download");
    } else {
      result.state = UPDATE_DOWNLOADING;
      snprintf(result.message,
               sizeof(result.message),
               "Downloading %s...",
               manifest.version);
    }
  } else if (result.state == UPDATE_WAIT_STORAGE) {
    if (update_submit_native(
            image, manifest.size, &manifest, !result.path[0])) {
      result.state = UPDATE_INSTALLING;
      snprintf(result.message,
               sizeof(result.message),
               "Installing update. Keep power connected.");
    } else if ((uint32_t)(now - waiting_since) > 30000) {
      finish(UPDATE_FAILED, "Storage is busy; finish transfers and retry");
    }
  } else if (active) {
    net_https_poll(now, utc);
    if (net_https_state() == HTTPS_FAILED) {
      char message[160];
      snprintf(message, sizeof(message), "%s", net_https_error());
      finish(UPDATE_FAILED, message);
    } else if (net_https_state() == HTTPS_DONE &&
               result.state == UPDATE_CHECKING) {
      UpdateVersion latest, running;
      if (!update_manifest_parse(manifest_bytes, net_https_size(), &manifest) ||
          !update_version_parse(manifest.version, &latest) ||
          !update_version_parse(FIRMFTP_VERSION, &running)) {
        finish(UPDATE_FAILED, "Invalid update manifest");
      } else if (update_version_compare(&latest, &running) <= 0) {
        // Also shown when nothing newer exists; only AVAILABLE can install.
        snprintf(
            result.version, sizeof(result.version), "%s", manifest.version);
        finish(UPDATE_CURRENT, "You have the latest version.");
      } else {
        net_https_cancel();
        result.state = UPDATE_AVAILABLE;
        result.can_install = true;
        snprintf(
            result.version, sizeof(result.version), "%s", manifest.version);
        snprintf(result.message,
                 sizeof(result.message),
                 result.path[0]
                     ? "Version %s is available. Install this update?"
                     : "Version %s. Launch file unavailable. "
                       "Save to default Luma payload? "
                       "Any existing file will be replaced.",
                 manifest.version);
      }
    } else if (net_https_state() == HTTPS_DONE &&
               result.state == UPDATE_DOWNLOADING) {
      if (!update_image_valid(image, net_https_size(), &manifest)) {
        finish(UPDATE_FAILED, "Downloaded FIRM failed verification");
      } else {
        net_https_cancel();
        result.state = UPDATE_WAIT_STORAGE;
        waiting_since = now;
        snprintf(result.message,
                 sizeof(result.message),
                 "Verified update; waiting for storage...");
      }
    }
  }
  if (!network_ready) {
    result.can_install = false;
  }
  result.can_check =
      network_ready && !path_pending && result.state != UPDATE_CHECKING &&
      result.state != UPDATE_DOWNLOADING &&
      result.state != UPDATE_WAIT_STORAGE &&
      result.state != UPDATE_INSTALLING && result.state != UPDATE_INSTALLED;
  result.received_bytes = result.total_bytes = 0;
  if (result.state == UPDATE_DOWNLOADING) {
    result.total_bytes = manifest.size;
    size_t received = net_https_received();
    result.received_bytes =
        received > manifest.size ? manifest.size : (uint32_t)received;
  }
  check_requested = install_requested = cancel_requested = false;
}
