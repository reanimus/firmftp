/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "system_save.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static bool cancel_now(void) {
  return true;
}
int main(int argc, char **argv) {
  if (argc == 1) {
    puts(
        "System-save parser built with ASan/UBSan; synthetic archive cases run "
        "in Python suite");
    return 0;
  }
  uint8_t *image = malloc(SYSTEM_SAVE_MAX + 1);
  uint8_t *workspace = malloc(SYSTEM_SAVE_MAX);
  uint8_t *config = malloc(SYSTEM_CONFIG_SIZE);
  assert(image && workspace && config);
  size_t size = fread(image, 1, SYSTEM_SAVE_MAX + 1, stdin);
  SystemSaveError result =
      system_save_config(image,
                         size,
                         workspace,
                         SYSTEM_SAVE_MAX,
                         config,
                         !strcmp(argv[1], "--cancel") ? cancel_now : NULL);
  printf("%u\n", result);
  if (!result) {
    assert(fwrite(config, 1, SYSTEM_CONFIG_SIZE, stdout) == SYSTEM_CONFIG_SIZE);
  } else {
    for (size_t i = 0; i < SYSTEM_CONFIG_SIZE; ++i) {
      assert(!config[i]);
    }
  }
  free(config);
  free(workspace);
  free(image);
}
