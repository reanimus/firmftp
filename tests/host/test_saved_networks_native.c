/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
static void *test_aligned_alloc(size_t alignment, size_t size);
static void test_heap_free(void *pointer);
#define aligned_alloc test_aligned_alloc
#define free test_heap_free
#include "../../source/arm11/saved_networks_native.c"
#undef aligned_alloc
#undef free

static unsigned opens, reads, closes, parses;
static bool fail_open, fail_read, fail_close, fail_parse, fail_allocate;
static uint32_t save_size = 0x10000;
static size_t live_size;
static void *live_allocation;
void wifi_secret_clear(void *buffer, size_t bytes) {
  memset(buffer, 0, bytes);
}
static void *test_aligned_alloc(size_t alignment, size_t size) {
  assert(alignment == 32 && size % alignment == 0 && !live_allocation);
  if (fail_allocate) {
    return NULL;
  }
  live_size = size;
  live_allocation = aligned_alloc(32, size);
  memset(live_allocation, 0xa5, size);
  return live_allocation;
}
static void test_heap_free(void *pointer) {
  assert(pointer == live_allocation);
  for (size_t i = 0; i < live_size; ++i) {
    assert(!((uint8_t *)pointer)[i]);
  }
  free(pointer);
  live_allocation = NULL;
}
uint32_t nwm_request_native(const void *input,
                            uint32_t input_size,
                            void *output,
                            uint32_t output_size,
                            unsigned operation,
                            uint32_t offset,
                            unsigned section,
                            bool (*cancel)(void)) {
  assert(!section);
  if (operation == NWM_OPEN_CONFIG) {
    assert(input_size == strlen(NWM_KEYS_DEFAULT) + 1);
    assert(!strcmp(input, NWM_KEYS_DEFAULT) &&
           output_size == sizeof(NwmContent));
    ++opens;
    ((NwmContent *)output)->size = save_size;
    return fail_open ? NWM_NOT_FOUND : 0;
  }
  if (operation == NWM_CLOSE) {
    assert(!input && !output && !cancel);
    ++closes;
    return fail_close ? NWM_FILESYSTEM : 0;
  }
  assert(operation == NWM_READ && !input && !input_size && output);
  assert(offset == reads * NWM_IO_MAX && offset < save_size);
  uint32_t remaining = save_size - offset;
  assert(output_size == (remaining < NWM_IO_MAX ? remaining : NWM_IO_MAX));
  assert((uintptr_t)output % 32 == 0);
  ++reads;
  memset(output, 0x6a, output_size);
  return fail_read ? NWM_IO : cancel && cancel() ? NWM_CANCELLED : 0;
}
SystemSaveError system_save_config(const uint8_t *image,
                                   size_t size,
                                   uint8_t *workspace,
                                   size_t workspace_size,
                                   uint8_t output[SYSTEM_CONFIG_SIZE],
                                   bool (*cancel)(void)) {
  (void)cancel;
  assert(size == save_size && workspace_size == ((size + 31u) & ~31u) &&
         workspace == image + workspace_size);
  assert(output == workspace + workspace_size);
  assert(live_size == workspace_size * 2 + SYSTEM_CONFIG_SIZE);
  for (size_t i = 0; i < size; ++i) {
    assert(image[i] == 0x6a);
  }
  memset(workspace, 0x5a, size);
  memset(output, 0x3a, SYSTEM_CONFIG_SIZE);
  return 0;
}
SystemSaveError saved_networks_parse(const uint8_t *config,
                                     size_t size,
                                     SavedNetworks *out) {
  ++parses;
  assert(size == SYSTEM_CONFIG_SIZE && config[0] == 0x3a);
  memset(out, 0x55, sizeof(*out));
  return fail_parse ? SYSTEM_SAVE_PROFILES : 0;
}
static bool cancel_now(void) {
  return true;
}
int main(void) {
  for (unsigned scenario = 0; scenario < 7; ++scenario) {
    opens = reads = closes = parses = 0;
    fail_open = scenario == 1;
    fail_read = scenario == 2;
    fail_close = scenario == 3;
    fail_parse = scenario == 4;
    fail_allocate = scenario == 5;
    SavedNetworks output;
    uint32_t result = saved_networks_load_native(
        NWM_KEYS_DEFAULT, &output, scenario == 6 ? cancel_now : NULL);
    assert(opens == 1 && closes == 1 && !live_allocation);
    assert((result != 0) == (scenario != 0));
    if (result) {
      for (size_t i = 0; i < sizeof(output); ++i) {
        assert(!((uint8_t *)&output)[i]);
      }
    } else {
      assert(parses == 1 && reads == 4);
    }
    for (size_t i = 0; i < sizeof(save_info); ++i) {
      assert(!((uint8_t *)&save_info)[i]);
    }
  }
  // Minimum/maximum and unaligned tails exercise allocation arithmetic and
  // the final short IPC read. Invalid sizes must close without allocating.
  fail_open = fail_read = fail_close = fail_parse = fail_allocate = false;
  const uint32_t sizes[] = {0,
                            0x1ff,
                            0x200,
                            NWM_IO_MAX - 1,
                            NWM_IO_MAX,
                            NWM_IO_MAX + 1,
                            SYSTEM_SAVE_MAX - 1,
                            SYSTEM_SAVE_MAX,
                            SYSTEM_SAVE_MAX + 1,
                            UINT32_MAX};
  for (unsigned i = 0; i < sizeof(sizes) / sizeof(*sizes); ++i) {
    save_size = sizes[i];
    opens = reads = closes = parses = 0;
    SavedNetworks output;
    uint32_t result =
        saved_networks_load_native(NWM_KEYS_DEFAULT, &output, NULL);
    bool valid = save_size >= 0x200 && save_size <= SYSTEM_SAVE_MAX;
    assert(result == (valid ? 0 : SYSTEM_SAVE_FORMAT));
    assert(opens == 1 && closes == 1 && !live_allocation);
    assert(reads == (valid ? (save_size + NWM_IO_MAX - 1) / NWM_IO_MAX : 0));
    assert(parses == (unsigned)valid);
    if (!valid) {
      for (size_t byte = 0; byte < sizeof(output); ++byte) {
        assert(!((uint8_t *)&output)[byte]);
      }
    }
  }
  puts(
      "Saved-network native reader: bounded IPC, close/error/cancel/allocation "
      "cleanup and secret erasure passed");
}

TouchCalibration native_touch_calibration;
