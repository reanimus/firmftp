/* SPDX-License-Identifier: GPL-3.0-or-later */
// Host-only byte-pipe adapter around the actual portable stream state machine.
// Real lwIP TCP is exercised separately by test_tcp.c; this is not a
// replacement server implementation and is never part of a native source search
// path.
#include "test_stream.h"
#include <unistd.h>

int main(void) {
  TestStream s;
  test_stream_init(&s, 0);
  uint8_t input[256];
  uint32_t now = 0;
  for (;;) {
    size_t n;
    const uint8_t *p;
    while ((p = test_stream_peek(&s, &n))) {
      ssize_t written = write(STDOUT_FILENO, p, n);
      if (written <= 0 || !test_stream_queued(&s, (size_t)written)) {
        return 2;
      }
    }
    if (s.result.error) {
      return 3;
    }
    ssize_t got = read(STDIN_FILENO, input, sizeof(input));
    if (got <= 0) {
      return got == 0 && s.result.done ? 0 : 4;
    }
    size_t used = test_stream_feed(&s, input, (size_t)got, ++now);
    if (used != (size_t)got) {
      return 5; /* Client protocol has one outstanding block. */
    }
  }
}
