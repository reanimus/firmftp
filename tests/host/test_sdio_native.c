/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

// Compile the real native binding without executing ARM barriers/MMIO.
// The fake session stops at the portable boundary; test_sdio.c exercises the
// controller/chip checks independently with a fake register interface.
#include "../../source/arm11/sdio_native.c"
#include "arm11/drivers/mcu.h"

static unsigned disabled_irqs;
static unsigned sessions;
static SdioError session_error;
static SdioContinuation expected_continuation;
static void *expected_task;

McuSysModel MCU_getSystemModel(void) {
  // Neither entry point may gate hardware discovery on the console model.
  abort();
}

void IRQ_disable(const Interrupt irq) {
  assert(irq == (disabled_irqs == 0 ? IRQ_TMIO2 : IRQ_TMIO2_IRQ));
  ++disabled_irqs;
}

void GPIO_write(Gpio gpio, u8 value) {
  (void)gpio;
  (void)value;
  abort();
}

uint32_t platform_ticks(void) {
  abort();
}

uint32_t platform_ticks_per_ms(void) {
  return 123;
}

void platform_fault(const char *reason) {
  (void)reason;
  abort();
}

static bool pump(void) {
  return true;
}

static void notify(SdioStage stage) {
  assert(stage == SDIO_STAGE_HOST);
}

static void continuation(const SdioLink *link,
                         const SdioResult *result,
                         void *task) {
  (void)link;
  (void)result;
  (void)task;
  abort();
}

SdioError sdio_session(const SdioIo *io,
                       SdioResult *result,
                       SdioContinuation run,
                       void *task) {
  ++sessions;
  assert(disabled_irqs == 2 && io->ticks_per_ms == 123);
  assert(run == expected_continuation && task == expected_task);
  assert(io->read16 && io->read32 && io->write16 && io->ticks && io->reset &&
         io->select_atheros);
  assert(io->service(io->ctx));
  io->stage(io->ctx, SDIO_STAGE_HOST);
  // The native wrapper must preserve portable probe errors, including an
  // unsupported controller/card/chip, instead of converting them to success.
  return result->error = session_error;
}

int main(void) {
  for (unsigned probe_only = 0; probe_only < 2; ++probe_only) {
    for (unsigned error_code = SDIO_OK; error_code <= SDIO_WIDTH_VERIFY;
         ++error_code) {
      session_error = (SdioError)error_code;
      disabled_irqs = sessions = 0;
      expected_continuation = probe_only ? NULL : continuation;
      expected_task = probe_only ? NULL : &sessions;
      SdioResult result;
      memset(&result, 0xa5, sizeof(result));
      SdioError error =
          probe_only ? sdio_probe_native(&result, pump, notify)
                     : sdio_session_native(
                           &result, pump, notify, continuation, &sessions);
      assert(error == session_error && result.error == error);
      assert(!result.identity_valid && !result.chip_id_valid &&
             !result.commands);
      assert(sessions == 1 && disabled_irqs == 2);
    }
  }
  puts(
      "native SDIO binding: model-independent discovery and error propagation "
      "PASS");
  return 0;
}
