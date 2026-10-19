/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "types.h"
#include "fs.h"
#include "radio.h"
#include "ftp_memory.h"
#include <stdio.h>
#include <string.h>

// Reserved FCRAM is initialized before configuration/radio startup. Keep this
// large SD input buffer out of the small ARM11 image/heap region.
static FTP_WORK uint8_t firmware_bytes[44000];
static alignas(32) FHandle firmware_handle;
static alignas(32) uint32_t firmware_count;
uint32_t radio_load_native(RadioFirmware *out, uint8_t *failed_blob) {
  const RadioProfile *profile = radio_profile();
  size_t used = 0;
  memset(out, 0, sizeof(*out));
  memset(firmware_bytes, 0, sizeof(firmware_bytes));
  for (unsigned i = 0; i < 4; ++i) {
    *failed_blob = (uint8_t)i;
    char path[128];
    int n = snprintf(path,
                     sizeof(path),
                     "sdmc:/3ds/firmftp/firmware/%s/%s",
                     profile->id,
                     profile->blobs[i].name);
    uint32_t size = profile->blobs[i].size;
    if (n < 0 || (size_t)n >= sizeof(path) || used > sizeof(firmware_bytes) ||
        size > sizeof(firmware_bytes) - used) {
      return RES_OUT_OF_RANGE;
    }
    Result res = fOpen(&firmware_handle, path, FA_READ | FA_OPEN_EXISTING);
    if (res) {
      return res;
    }
    if (fSize(firmware_handle) != size) {
      res = RES_OUT_OF_RANGE;
    } else {
      firmware_count = 0;
      res =
          fRead(firmware_handle, firmware_bytes + used, size, &firmware_count);
      if (!res && firmware_count != size) {
        res = 203; /* Explicit short read. */
      }
    }
    Result closed = fClose(firmware_handle);
    if (!res) {
      res = closed;
    }
    if (res) {
      return res;
    }
    out->data[i] = firmware_bytes + used;
    out->size[i] = size;
    used += (size + 31u) & ~31u;
  }
  *failed_blob = 255;
  return 0;
}
