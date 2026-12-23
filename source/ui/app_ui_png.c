/* SPDX-License-Identifier: GPL-3.0-only */
#include "screenshot.h"
#include "settings.h"
#include "lvgl.h"
#include <stdlib.h>
#include <string.h>

// Build only the memory encoder from the pinned LVGL distribution. Keep the
// LVGL image decoder disabled. Use fallible allocations on the unified heap.
#undef LV_USE_LODEPNG
#define LV_USE_LODEPNG 1
#define LODEPNG_NO_COMPILE_DECODER
#define LODEPNG_NO_COMPILE_DISK
#define LODEPNG_NO_COMPILE_ALLOCATORS
#define LODEPNG_NO_COMPILE_ERROR_TEXT
// The imported encoder range-checks an unsigned enum against zero. Relax only
// that diagnostic, and only for the included source, instead of patching it.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wtype-limits"
#include "src/libs/lodepng/lodepng.c"
#pragma GCC diagnostic pop

void *lodepng_malloc(size_t size) {
  return malloc(size);
}
void *lodepng_realloc(void *ptr, size_t size) {
  return realloc(ptr, size);
}
void lodepng_free(void *ptr) {
  free(ptr);
}

enum {
  kWidth = 400,
  kHeight = 240,
  kRgbBytes = kWidth * kHeight * 2 * 3
};

static void copy_screen(uint8_t *output,
                        const uint16_t *frame,
                        unsigned width) {
  for (unsigned x = 0; x < width; ++x) {
    for (unsigned y = 0; y < kHeight; ++y) {
      uint16_t pixel = frame[x * kHeight + kHeight - 1 - y];
      uint8_t *rgb = output + (y * kWidth + x + (kWidth - width) / 2) * 3;
      unsigned red = pixel >> 11, green = (pixel >> 5) & 63, blue = pixel & 31;
      rgb[0] = (red << 3) | (red >> 2);
      rgb[1] = (green << 2) | (green >> 4);
      rgb[2] = (blue << 3) | (blue >> 2);
    }
  }
}

uint8_t *screenshot_encode(const uint16_t *top,
                           const uint16_t *bottom,
                           size_t *size) {
  *size = 0;
  uint8_t *pixels = calloc(1, kRgbBytes);
  if (!pixels) {
    return NULL;
  }
  copy_screen(pixels, top, kWidth);
  copy_screen(pixels + kRgbBytes / 2, bottom, 320);

  // Stored DEFLATE blocks keep the main-loop work bounded regardless of
  // screen contents. Avoid palette analysis and adaptive row filtering.
  LodePNGState state;
  lodepng_state_init(&state);
  state.info_raw.colortype = state.info_png.color.colortype = LCT_RGB;
  state.encoder.auto_convert = 0;
  state.encoder.filter_strategy = LFS_ZERO;
  state.encoder.zlibsettings.btype = 0;
  uint8_t *encoded = NULL;
  size_t length = 0;
  unsigned error =
      lodepng_encode(&encoded, &length, pixels, kWidth, kHeight * 2, &state);
  lodepng_state_cleanup(&state);
  settings_erase(pixels, kRgbBytes);
  free(pixels);

  uint8_t *result = NULL;
  if (!error && length && length <= SCREENSHOT_MAX_BYTES) {
    // Reserve complete cache lines even for the final partial line.
    result = aligned_alloc(32, (length + 31u) & ~(size_t)31);
    if (result) {
      memcpy(result, encoded, length);
      *size = length;
    }
  }
  if (encoded) {
    settings_erase(encoded, length);
    free(encoded);
  }
  return result;
}
