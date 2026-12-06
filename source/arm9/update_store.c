/* SPDX-License-Identifier: GPL-3.0-only */
#include "update_native.h"
#include "digest.h"
#include "build_id.h"
#include "fs.h"
#include <stdio.h>
#include <string.h>

// Owned by the single ARM9 dispatch transaction. No FTP/settings command can
// interleave between identity inspection and publication. Existing open FTP
// readers/writers are still refused by the shared filesystem locks.
static uint8_t block[4096];
static Result inspect_file(const char *path,
                           size_t expected_size,
                           const uint8_t *expected_digest,
                           bool require_running) {
  FHandle handle;
  Result result = fOpen(&handle, path, FA_READ | FA_OPEN_EXISTING);
  if (result) {
    return result;
  }
  uint32_t size = fSize(handle);
  Sha256Context hash = {0};
  bool identity = false;
  size_t matched = 0;
  static const char marker[] = FIRMFTP_BUILD_ID;
  if (size < 512 || size > UPDATE_IMAGE_MAX ||
      (expected_size && size != expected_size) || !sha256_start(&hash)) {
    result = RES_INVALID_ARG;
  }
  for (uint32_t offset = 0; !result && offset < size;) {
    uint32_t count = size - offset, received = 0;
    if (count > sizeof(block)) {
      count = sizeof(block);
    }
    result = fRead(handle, block, count, &received);
    if (!result && (received != count || !sha256_update(&hash, block, count))) {
      result = RES_FR_DISK_ERR;
    }
    if (!result && !offset && memcmp(block, "FIRM", 4)) {
      result = RES_INVALID_ARG;
    }
    for (unsigned i = 0; !result && require_running && i < received; ++i) {
      if (block[i] == (uint8_t)marker[matched]) {
        if (++matched == sizeof(marker)) {
          identity = true;
          matched = 0;
        }
      } else {
        matched = block[i] == (uint8_t)marker[0] ? 1 : 0;
      }
    }
    offset += count;
  }
  uint8_t digest[32];
  if (!result && (!sha256_finish(digest, &hash) ||
                  (expected_digest && memcmp(digest, expected_digest, 32)) ||
                  (require_running && !identity))) {
    result = RES_INVALID_ARG;
  }
  sha256_clear(&hash);
  Result closed = fClose(handle);
  return result ? result : closed;
}
uint32_t update_target_native(char output[UPDATE_PATH_MAX]) {
  if (!update_launch_path(firmftp_loader_path, UPDATE_PATH_MAX, output)) {
    return UPDATE_PATH_FALLBACK;
  }
  FILINFO info;
  Result status = fStat(output, &info);
  if (status == RES_FR_NO_FILE || status == RES_FR_NO_PATH ||
      (!status && (info.fattrib & AM_DIR))) {
    output[0] = 0;
    return UPDATE_PATH_FALLBACK;
  }
  return status;
}
uint32_t update_install_native(const void *image,
                               size_t size,
                               const UpdateManifest *manifest,
                               bool fallback) {
  char path[UPDATE_PATH_MAX], temporary[UPDATE_PATH_MAX + 32],
      backup[UPDATE_PATH_MAX + 32];
  if ((!fallback &&
       !update_launch_path(
           firmftp_loader_path, sizeof(firmftp_loader_path), path)) ||
      !update_image_valid(image, size, manifest)) {
    return RES_INVALID_ARG;
  }
  if (fallback) {
    snprintf(path, sizeof(path), "%s", UPDATE_FALLBACK_PATH);
  }
  snprintf(temporary, sizeof(temporary), "%s.update-tmp", path);
  snprintf(backup, sizeof(backup), "%s.update-bak", path);
  FILINFO info;
  Result result = fStat(backup, &info);
  if (result != RES_FR_NO_FILE) {
    return result ? result : RES_FR_EXIST;
  }
  // The fallback command carries explicit consent to replace this fixed file.
  // Unlike the loader path, it need not contain the running build.
  if (fallback) {
    result = fStat(path, &info);
    if (result && result != RES_FR_NO_FILE) {
      return result;
    }
    if (!result && (info.fattrib & AM_DIR)) {
      return RES_FR_DENIED;
    }
    result = RES_OK;
  } else {
    result = inspect_file(path, 0, NULL, true);
  }
  if (result) {
    return result;
  }
  FHandle handle;
  result = fOpen(&handle, temporary, FA_WRITE | FA_CREATE_NEW);
  if (result) {
    return result;
  }
  for (size_t offset = 0; !result && offset < size;) {
    uint32_t count = size - offset, written = 0;
    if (count > sizeof(block)) {
      count = sizeof(block);
    }
    result = fWrite(handle, (const uint8_t *)image + offset, count, &written);
    if (!result && written != count) {
      result = RES_FR_DISK_ERR;
    }
    offset += count;
  }
  if (!result) {
    result = fSync(handle);
  }
  Result closed = fClose(handle);
  if (!result) {
    result = closed;
  }
  if (!result) {
    result = inspect_file(temporary, size, manifest->sha256, false);
  }
  if (result) {
    if (!closed) {
      (void)fUnlink(temporary);
    }
    return result;
  }
  // fReplace reserves the backup, respects file/ancestor locks, and rolls back
  // only if the destination is definitely absent. Ambiguous failures retain
  // recovery files. FAT rename cannot promise power-loss atomic replacement.
  return fReplace(temporary, path, backup);
}
