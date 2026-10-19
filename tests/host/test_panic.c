/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "platform_panic.h"
#include <assert.h>
#include <stdio.h>

enum {
  COMMAND = 0x123,
  RESPONSE = 0x80000000u
};

typedef struct {
  uint32_t clock, step, words[8];
  unsigned count;
  unsigned at;
  unsigned sent;
  bool blocked;
  bool flood;
} Fake;

static uint32_t ticks(void *ctx) {
  Fake *f = ctx;
  f->clock += f->step;
  return f->clock;
}

static bool ready(void *ctx) {
  return !((Fake *)ctx)->blocked;
}

static void send(void *ctx, uint32_t word) {
  Fake *f = ctx;
  assert(word == COMMAND);
  ++f->sent;
}

static bool receive(void *ctx, uint32_t *word) {
  Fake *f = ctx;
  if (f->flood) {
    *word = (f->at++ % 2) ? 0 : RESPONSE | 0x42;
    return true;
  }
  if (f->at == f->count) {
    return false;
  }
  *word = f->words[f->at++];
  return true;
}

int main(void) {
  Fake f = {.step = 1, .words = {RESPONSE | COMMAND, 0}, .count = 2};
  PlatformPanicIo io = {&f, ticks, ready, send, receive, 1};
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
             PLATFORM_PANIC_PREPARED &&
         f.sent == 1);
  f = (Fake){
      .step = 1,
      .words = {RESPONSE | 0x42, RESPONSE | COMMAND, RESPONSE | COMMAND, 0},
      .count = 4};
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
             PLATFORM_PANIC_PREPARED &&
         f.at == 4);
  f = (Fake){.step = 1, .words = {RESPONSE | COMMAND, 7}, .count = 2};
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
         PLATFORM_PANIC_PEER_ERROR);
  f = (Fake){.step = 1, .blocked = true, .clock = UINT32_MAX - 20};
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
             PLATFORM_PANIC_SEND_TIMEOUT &&
         !f.sent);
  f = (Fake){.step = 1, .clock = UINT32_MAX - 20};
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
             PLATFORM_PANIC_ACK_TIMEOUT &&
         f.sent == 1);
  f = (Fake){.step = 1, .words = {RESPONSE | COMMAND}, .count = 1};
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
         PLATFORM_PANIC_ACK_TIMEOUT);
  f = (Fake){.step = 1, .words = {COMMAND, 0}, .count = 2};
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
         PLATFORM_PANIC_PROTOCOL);
  f = (Fake){.step = 1, .flood = true};
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
             PLATFORM_PANIC_ACK_TIMEOUT &&
         f.sent == 1);
  io.ticks_per_ms = UINT32_MAX;
  assert(platform_panic_prepare(&io, COMMAND, RESPONSE) ==
         PLATFORM_PANIC_ARGUMENT);
  bool released = false;
  assert(!platform_panic_key_pressed(1, 15, &released));
  assert(!platform_panic_key_pressed(0, 15, &released));
  assert(platform_panic_key_pressed(8, 15, &released));
  released = false;
  assert(!platform_panic_key_pressed(16, 15, &released) && released);
  assert(platform_panic_key_pressed(2, 15, &released));
  assert(platform_panic_stack_words(0x1000, 0x1000, 0x2000, 72) == 72);
  assert(platform_panic_stack_words(0x1ffc, 0x1000, 0x2000, 72) == 1);
  assert(!platform_panic_stack_words(0x1001, 0x1000, 0x2000, 72));
  assert(!platform_panic_stack_words(0x2000, 0x1000, 0x2000, 72));
  assert(!platform_panic_stack_words(0x0ffc, 0x1000, 0x2000, 72));
  assert(!platform_panic_stack_words(0x1000, 0x2000, 0x1000, 72));
  puts(
      "Panic: cleanup acknowledgement/error/deadlines/wrap, held-key release "
      "and stack bounds passed");
}
