/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "radio.h"
#include "nwm.h"
#include <string.h>

// The pool identifies type 4 by slot, not size or digest. Returned pointers
// borrow the decompressed code until the native caller copies the four blobs.
uint32_t radio_extract_firmware(const uint8_t *code,
                                size_t size,
                                RadioFirmware *out,
                                bool (*cancel)(void)) {
  if (!out) {
    return NWM_ARGUMENT;
  }
  memset(out, 0, sizeof(*out));
  uint32_t starts[4], sizes[4];
  NwmError error = nwm_pool(code, size, starts, sizes, cancel);
  if (error) {
    return error;
  }
  const RadioProfile *profile = radio_profile();
  for (unsigned i = 0; i < 4; ++i) {
    if (!radio_firmware_size_valid(profile, i, sizes[i])) {
      return NWM_BLOBS;
    }
  }
  uint32_t expanded;
  if (!radio_lz_size(code + starts[1],
                     sizes[1],
                     profile->dataset_load - profile->main_load,
                     &expanded)) {
    return NWM_COMPRESSION;
  }
  for (unsigned i = 0; i < 4; ++i) {
    out->data[i] = code + starts[i];
    out->size[i] = sizes[i];
  }
  return NWM_OK;
}
