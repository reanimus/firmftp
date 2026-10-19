/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "radio.h"
#include "tinycrypt/sha256.h"
#include <limits.h>
#include <string.h>
#include "firmware_profile.h"

_Static_assert(UINT_MAX == UINT32_MAX,
               "TinyCrypt SHA-256 requires 32-bit unsigned int");
const RadioProfile *radio_profile(void) {
  return &firmware_profile;
}

bool radio_sha256(const void *data, size_t size, uint8_t digest[32]) {
  struct tc_sha256_state_struct state;
  if (!data || !digest || size > UINT_MAX) {
    return false;
  }
  return tc_sha256_init(&state) == 1 &&
         tc_sha256_update(&state, data, (unsigned)size) == 1 &&
         tc_sha256_final(digest, &state) == 1;
}

bool radio_firmware_size_valid(const RadioProfile *profile,
                               unsigned blob,
                               size_t size) {
  return profile && blob < 4 && size &&
         (blob == 1 ? size <= 43000 : size == profile->blobs[blob].size);
}

RadioError radio_verify_firmware(const RadioProfile *profile,
                                 const RadioFirmware *firmware,
                                 uint8_t *verified,
                                 uint8_t *mismatch_mask) {
  if (!profile || !firmware || !verified || !mismatch_mask) {
    return RADIO_ARGUMENT;
  }
  *verified = 0;
  *mismatch_mask = 0;
  for (unsigned i = 0; i < 4; ++i) {
    uint8_t hash[32];
    if (!firmware->data[i] ||
        !radio_firmware_size_valid(profile, i, firmware->size[i])) {
      return RADIO_FIRMWARE_SIZE;
    }
    if (!radio_sha256(firmware->data[i], firmware->size[i], hash)) {
      return RADIO_FIRMWARE_HASH;
    }
    if (memcmp(hash, profile->blobs[i].sha256, sizeof(hash))) {
      *mismatch_mask |= (uint8_t)(1u << i);
    }
    ++*verified;
  }
  return RADIO_OK;
}

// Atheros tag/varint LZ stream, GBATEK DSi SD/MMC Firmware Wifi Firmware.
// Count output without materializing it; verify every backwards reference and
// the zero padding BMI sends. This is not Nintendo ExeFS backwards LZSS.
// Restrict the whole expansion below the dataset, before any target mutation.
static bool varint(const uint8_t *p, size_t n, size_t *at, uint32_t *value) {
  uint32_t v = 0;
  for (unsigned i = 0; i < 5; ++i) {
    if (*at >= (n + 3u) / 4u * 4u) {
      return false;
    }
    uint8_t b = *at < n ? p[*at] : 0;
    ++*at;
    if (v > UINT32_MAX >> 7) {
      return false;
    }
    v = (v << 7) | (b & 127u);
    if (!(b & 128u)) {
      *value = v;
      return true;
    }
  }
  return false;
}

bool radio_lz_size(const uint8_t *p,
                   size_t n,
                   size_t limit,
                   uint32_t *expanded) {
  if (!p || !n || n > 43000 || !expanded || limit > UINT32_MAX) {
    return false;
  }
  size_t at = 1, out = 0, padded = (n + 3u) / 4u * 4u;
  while (at < padded) {
    uint8_t b = at < n ? p[at] : 0;
    ++at;
    uint32_t count = 1;
    if (b == p[0]) {
      if (!varint(p, n, &at, &count)) {
        return false;
      }
      if (count) {
        uint32_t distance;
        if (!varint(p, n, &at, &distance) || !distance || distance > out ||
            count > distance) {
          return false;
        }
      } else {
        count = 1;
      }
    }
    if (count > limit - out) {
      return false;
    }
    out += count;
  }
  if (!out) {
    return false;
  }
  *expanded = (uint32_t)out;
  return true;
}
