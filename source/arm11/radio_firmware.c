/* SPDX-License-Identifier: GPL-3.0-only */
#include "types.h"
#include "fs.h"
#include "radio.h"
#include "ftp_memory.h"
#include "nwm.h"
#include "platform.h"
#include "wifi_auth.h"
#include "drivers/pxi.h"
#include "ipc_arguments.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

// Reserved FCRAM is initialized before configuration/radio startup. Keep this
// large SD input buffer out of the small ARM11 image/heap region.
static FTP_WORK uint8_t firmware_bytes[44608];
static alignas(32) FHandle firmware_handle[8];
static alignas(32) uint32_t firmware_count[8];
_Static_assert(sizeof(firmware_handle) == 32 && sizeof(firmware_count) == 32,
               "IPC scalar outputs must own their cache lines");
static uint32_t load_sd(RadioFirmware *out,
                        uint8_t *failed_blob,
                        bool (*cancel)(void)) {
  const RadioProfile *profile = radio_profile();
  size_t used = 0;
  memset(out, 0, sizeof(*out));
  memset(firmware_bytes, 0, sizeof(firmware_bytes));
  for (unsigned i = 0; i < 4; ++i) {
    if (cancel && cancel()) {
      return NWM_CANCELLED;
    }
    *failed_blob = (uint8_t)i;
    char path[128];
    int n = snprintf(path,
                     sizeof(path),
                     "sdmc:/3ds/firmftp/firmware/%s/%s",
                     profile->id,
                     profile->blobs[i].name);
    if (n < 0 || (size_t)n >= sizeof(path)) {
      return RES_OUT_OF_RANGE;
    }
    Result res = fOpen(firmware_handle, path, FA_READ | FA_OPEN_EXISTING);
    if (res) {
      return res;
    }
    uint32_t size = fSize(firmware_handle[0]);
    if (!radio_firmware_size_valid(profile, i, size) ||
        used > sizeof(firmware_bytes) || size > sizeof(firmware_bytes) - used) {
      res = RES_OUT_OF_RANGE;
    } else {
      firmware_count[0] = 0;
      res = fRead(
          firmware_handle[0], firmware_bytes + used, size, firmware_count);
      if (!res && firmware_count[0] != size) {
        res = 203; /* Explicit short read. */
      }
    }
    Result closed = fClose(firmware_handle[0]);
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

static FTP_WORK NwmContent nand_content;
static FTP_WORK char key_path_buffer[NWM_KEYS_PATH_MAX];
static FTP_WORK FILINFO override_info;

// The caller pauses/drains logging before entry. While ARM9 owns a request,
// pump only UI/clock work; cancellation drains that request before cleanup.
uint32_t nwm_request_native(const void *input,
                            uint32_t input_size,
                            void *output,
                            uint32_t output_size,
                            unsigned operation,
                            uint32_t offset,
                            unsigned section,
                            bool (*cancel)(void)) {
  uint32_t arguments[FIRMFTP_IPC_WORDS(IPC_CMD9_NWM)] = {0};
  ipc_set_buffer(arguments, 0, input, input_size);
  ipc_set_buffer(arguments, 1, output, output_size);
  ipc_set_parameter(arguments, IPC_CMD9_NWM, 0, operation);
  ipc_set_parameter(arguments, IPC_CMD9_NWM, 1, offset);
  ipc_set_parameter(arguments, IPC_CMD9_NWM, 2, section);
  if (!PXI_beginCmd(IPC_CMD9_NWM, arguments, FIRMFTP_IPC_WORDS(IPC_CMD9_NWM))) {
    platform_fault("NWM_IPC_OWNER");
  }
  u32 result = 0;
  bool cancelled = false;
  while (!PXI_pollCmd(&result)) {
    if (cancel && cancel()) {
      cancelled = true;
    }
  }
  return cancelled && !result ? NWM_CANCELLED : result;
}

static uint32_t decrypt_region(uint8_t *module,
                               uint32_t offset,
                               uint32_t bytes,
                               unsigned section,
                               bool (*cancel)(void)) {
  for (uint32_t at = 0; at < bytes;) {
    if (cancel && cancel()) {
      return NWM_CANCELLED;
    }
    uint32_t chunk = bytes - at > NWM_IO_MAX ? NWM_IO_MAX : bytes - at;
    uint32_t error = nwm_request_native(module,
                                        512,
                                        module + offset + at,
                                        chunk,
                                        NWM_CRYPT,
                                        at,
                                        section,
                                        cancel);
    if (error) {
      return error;
    }
    at += chunk;
  }
  return NWM_OK;
}

static uint32_t load_nand(RadioFirmware *out,
                          const char *key_path,
                          bool (*cancel)(void),
                          void (*progress)(const char *)) {
  uint8_t *module = NULL, *code_buffer = NULL;
  uint32_t error;
  size_t module_size = 0;
  size_t path_size = strlen(key_path);
  if (!nwm_key_path_valid(key_path, path_size)) {
    return NWM_ARGUMENT;
  }
  memcpy(key_path_buffer, key_path, path_size + 1);
  progress("FW NAND OPEN");
  error = nwm_request_native(key_path_buffer,
                             (uint32_t)path_size + 1,
                             &nand_content,
                             sizeof(nand_content),
                             NWM_OPEN,
                             0,
                             0,
                             cancel);
  if (error) {
    goto cleanup;
  }
  module_size = nand_content.size;
  if (module_size < 0xa00 || module_size > NWM_MODULE_MAX ||
      module_size % 512) {
    error = NWM_NCCH;
    goto cleanup;
  }
  module = aligned_alloc(32, module_size);
  if (!module) {
    error = NWM_MEMORY;
    goto cleanup;
  }
  progress("FW NAND READ");
  for (uint32_t at = 0; at < module_size;) {
    if (cancel && cancel()) {
      error = NWM_CANCELLED;
      goto cleanup;
    }
    uint32_t bytes =
        module_size - at > NWM_IO_MAX ? NWM_IO_MAX : (uint32_t)module_size - at;
    error = nwm_request_native(
        NULL, 0, module + at, bytes, NWM_READ, at, 0, cancel);
    if (error) {
      goto cleanup;
    }
    at += bytes;
  }
  progress("FW CONTENT CHECK");
  uint8_t hash[32];
  if (!nwm_hash(module, module_size, hash) ||
      memcmp(hash, nand_content.content_hash, 32)) {
    error = NWM_CONTENT_HASH;
    goto cleanup;
  }
  NwmLayout layout;
  error = nwm_ncch(module, module_size, &layout);
  if (error) {
    goto cleanup;
  }
  progress("FW NCCH DECRYPT");
  if (layout.encrypted) {
    error = decrypt_region(module, 0x200, 0x400, 1, cancel);
    if (!error) {
      error = decrypt_region(
          module, layout.exefs_offset, layout.exefs_size, 2, cancel);
    }
    if (error) {
      goto cleanup;
    }
  }
  const uint8_t *code;
  size_t code_size;
  bool compressed;
  error =
      nwm_code(module, module_size, &layout, &code, &code_size, &compressed);
  if (error) {
    goto cleanup;
  }
  progress("FW CODE UNPACK");
  if (compressed) {
    code_buffer = aligned_alloc(32, NWM_CODE_MAX);
    if (!code_buffer) {
      error = NWM_MEMORY;
      goto cleanup;
    }
    memcpy(code_buffer, code, code_size);
    error = nwm_unpack(code_buffer, code_size, NWM_CODE_MAX, &code_size);
    if (error) {
      goto cleanup;
    }
    code = code_buffer;
  }
  progress("FW TYPE4 EXTRACT");
  RadioFirmware extracted;
  error = radio_extract_firmware(code, code_size, &extracted, cancel);
  if (error) {
    goto cleanup;
  }
  size_t used = 0;
  for (unsigned i = 0; i < 4; ++i) {
    size_t length = extracted.size[i];
    if (used > sizeof(firmware_bytes) ||
        length > sizeof(firmware_bytes) - used) {
      error = NWM_BLOBS;
      goto cleanup;
    }
    memcpy(firmware_bytes + used, extracted.data[i], length);
    out->data[i] = firmware_bytes + used;
    out->size[i] = length;
    used += (length + 31) & ~(size_t)31;
  }
  out->from_nand = true;
  out->nwm_version = nand_content.title_version;
  out->nand_keys_loaded = nand_content.keys_loaded;
cleanup:
  // CLOSE is unconditional, including cancelled OPEN/READ and all parse errors.
  // Its own completion must be collected before any buffer is freed.
  {
    uint32_t closed =
        nwm_request_native(NULL, 0, NULL, 0, NWM_CLOSE, 0, 0, NULL);
    if (!error) {
      error = closed;
    }
  }
  if (module) {
    // Standard free lets optimizers discard a plain memset. Preserve explicit
    // erasure of private NAND input before returning it to the shared heap.
    wifi_secret_clear(module, module_size);
    free(module);
  }
  if (code_buffer) {
    wifi_secret_clear(code_buffer, NWM_CODE_MAX);
    free(code_buffer);
  }
  memset(&nand_content, 0, sizeof(nand_content));
  if (error) {
    memset(out, 0, sizeof(*out));
    memset(firmware_bytes, 0, sizeof(firmware_bytes));
  }
  return error;
}

uint32_t radio_load_native(RadioFirmware *out,
                           const char *nand_keys_path,
                           uint8_t *failed_blob,
                           bool (*cancel)(void),
                           void (*progress)(const char *)) {
  if (!out || !failed_blob || !progress || !nand_keys_path) {
    return NWM_ARGUMENT;
  }
  memset(out, 0, sizeof(*out));
  memset(firmware_bytes, 0, sizeof(firmware_bytes));
  *failed_blob = 255;
  const RadioProfile *profile = radio_profile();
  bool override = false;
  // Any supplied member makes this an explicit SD set. Partial/invalid sets
  // fail visibly instead of silently falling back to the installed NWM.
  for (unsigned i = 0; i < 4; ++i) {
    if (cancel && cancel()) {
      return NWM_CANCELLED;
    }
    char path[128];
    int length = snprintf(path,
                          sizeof(path),
                          "sdmc:/3ds/firmftp/firmware/%s/%s",
                          profile->id,
                          profile->blobs[i].name);
    if (length < 0 || (size_t)length >= sizeof(path)) {
      return NWM_ARGUMENT;
    }
    Result result = fStat(path, &override_info);
    if (!result) {
      override = true;
    } else if (result != RES_FR_NO_FILE && result != RES_FR_NO_PATH) {
      return result;
    }
  }
  if (override) {
    progress("FW SD LOAD");
    return load_sd(out, failed_blob, cancel);
  }
  return load_nand(out, nand_keys_path, cancel, progress);
}
