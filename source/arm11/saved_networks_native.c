/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "touch_native.h"
#include "saved_networks.h"
#include "nwm.h"
#include "ftp_memory.h"
#include "wifi_auth.h"
#include <stdlib.h>
#include <string.h>

static FTP_WORK NwmContent save_info;
static FTP_WORK char save_key_path[NWM_KEYS_PATH_MAX];

static uint32_t load_system_config(const char *key_path,
                                   SavedNetworks *out,
                                   bool (*cancel)(void)) {
  if (out) {
    memset(out, 0, sizeof(*out));
  }
  if (!key_path || !nwm_key_path_valid(key_path, strlen(key_path))) {
    return NWM_ARGUMENT;
  }
  strcpy(save_key_path, key_path);
  uint32_t error = nwm_request_native(save_key_path,
                                      strlen(save_key_path) + 1,
                                      &save_info,
                                      sizeof(save_info),
                                      NWM_OPEN_CONFIG,
                                      0,
                                      0,
                                      cancel);
  uint8_t *allocation = NULL;
  size_t allocation_size = 0;
  if (error) {
    goto done;
  }
  if (save_info.size < 0x200 || save_info.size > SYSTEM_SAVE_MAX) {
    error = SYSTEM_SAVE_FORMAT;
    goto done;
  }
  size_t aligned_size = (save_info.size + 31u) & ~31u;
  allocation_size = aligned_size * 2 + SYSTEM_CONFIG_SIZE;
  allocation = aligned_alloc(32, allocation_size);
  if (!allocation) {
    error = NWM_MEMORY;
    goto done;
  }
  for (uint32_t offset = 0; offset < save_info.size;) {
    uint32_t bytes = save_info.size - offset;
    if (bytes > NWM_IO_MAX) {
      bytes = NWM_IO_MAX;
    }
    error = nwm_request_native(
        NULL, 0, allocation + offset, bytes, NWM_READ, offset, 0, cancel);
    if (error) {
      goto done;
    }
    offset += bytes;
  }
  uint8_t *workspace = allocation + aligned_size;
  uint8_t *config = workspace + aligned_size;
  error = system_save_config(
      allocation, save_info.size, workspace, aligned_size, config, cancel);
  if (!error) {
    touch_calibration_parse(
        config, SYSTEM_CONFIG_SIZE, &native_touch_calibration);
    if (out) {
      error = saved_networks_parse(config, SYSTEM_CONFIG_SIZE, out);
    }
  }
done:;
  uint32_t closed = nwm_request_native(NULL, 0, NULL, 0, NWM_CLOSE, 0, 0, NULL);
  if (!error) {
    error = closed;
  }
  if (allocation) {
    wifi_secret_clear(allocation, allocation_size);
    free(allocation);
  }
  wifi_secret_clear(&save_info, sizeof(save_info));
  wifi_secret_clear(save_key_path, sizeof(save_key_path));
  if (error && out) {
    wifi_secret_clear(out, sizeof(*out));
  }
  return error;
}

uint32_t saved_networks_load_native(const char *key_path,
                                    SavedNetworks *out,
                                    bool (*cancel)(void)) {
  if (!out) {
    return NWM_ARGUMENT;
  }
  return load_system_config(key_path, out, cancel);
}
uint32_t touch_calibration_load_native(const char *key_path,
                                       bool (*cancel)(void)) {
  return load_system_config(key_path, NULL, cancel);
}
