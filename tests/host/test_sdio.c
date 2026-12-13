/* SPDX-License-Identifier: GPL-3.0-only */
#include "sdio.h"
#include "sdio_tmio_regs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Run the actual target probe against a controller with independent time,
// W0C status, command responses, 16-bit FIFO, and injected missing
// edges/errors. This tests logic, not native register access or electrical
// timing.
typedef struct {
  uint8_t card[0x20000];
  uint16_t regs[0x110 / 2];
  uint32_t tick;
  uint32_t step;
  uint32_t status;
  uint32_t response;
  uint32_t arg;
  uint32_t error_status;
  uint32_t commands;
  uint32_t chip;
  uint32_t read_window;
  uint32_t read_bytes;
  uint32_t write_bytes;
  uint16_t current_cmd;
  uint8_t fifo[512];
  unsigned fifo_pos;
  unsigned fifo_size;
  unsigned fifo_addr;
  unsigned radio_asserts;
  unsigned radio_releases;
  unsigned cmd52_writes;
  unsigned cmd53_writes;
  unsigned ready_after;
  unsigned ready_reads;
  unsigned ocr_calls;
  bool radio_reset;
  bool selected;
  bool bad_host;
  bool busy_forever;
  bool no_response;
  bool error_no_response;
  bool ocr_never_ready;
  bool func_never_ready;
  bool no_fifo;
  bool no_data_end;
  bool defer_data_end;
  bool data_end_pending;
  uint32_t service_delay_ticks;
  unsigned service_calls;
  bool stale_reset;
  bool extension;
  unsigned transfer_error_phase, transfer_status_reads;
  uint32_t cancel_tick;
  uint32_t r5_error;
  uint32_t ocr;
  bool clock_test;
  bool clock_readback_bad;
  bool clock_ready_bad;
  unsigned clock_steps;
  bool width_test;
  unsigned width_fault;
  unsigned width_host_writes;
  unsigned width_card_writes;
} Fake;

static Fake f;

static void defaults(void) {
  memset(&f, 0, sizeof(f));
  f.step = 1;
  f.chip = 0x02000001u;
  f.ocr = 0x10100000u;
  f.card[0] = 0x11;
  f.card[1] = 1;
  f.card[8] = 2;
  f.card[9] = 0;
  f.card[10] = 0x10;
  const uint8_t cis[] = {0x20, 4, 0x71, 2, 0, 2, 0x22, 4, 0, 0, 2, 0x32, 0xff};
  memcpy(f.card + 0x1000, cis, sizeof(cis));
  f.card[0x109] = 0;
  f.card[0x10a] = 0x11;
  f.card[0x110] = 128;
}

static uint32_t ticks(void *ctx) {
  Fake *s = ctx;
  s->tick += s->step;
  return s->tick;
}

static bool service(void *ctx) {
  Fake *s = ctx;
  ++s->service_calls;
  s->tick += s->service_delay_ticks;
  s->service_delay_ticks = 0;
  return s->cancel_tick && s->tick >= s->cancel_tick;
}

static void stage(void *ctx, SdioStage n) {
  (void)ctx;
  assert(n <= SDIO_STAGE_DATA_WIDTH);
}

static void reset(void *ctx, bool asserted) {
  Fake *s = ctx;
  s->radio_reset = asserted;
  if (asserted) {
    ++s->radio_asserts;
  } else {
    ++s->radio_releases;
    if (!s->stale_reset) {
      s->card[2] = 0;
      s->card[3] = 0;
      s->card[4] = 0;
      s->card[7] = 0;
    }
  }
}

static void select_radio(void *ctx) {
  ((Fake *)ctx)->selected = true;
}

static void fifo_done(Fake *s) {
  if (s->fifo_pos < s->fifo_size) {
    return;
  }
  s->status &= ~(SDIO_STAT_RX | SDIO_STAT_TX | SDIO_STAT_BUSY);
  if (s->defer_data_end) {
    s->data_end_pending = true;
  } else if (!s->no_data_end) {
    s->status |= SDIO_STAT_DATA_END;
  }
  if (s->current_cmd == SDIO_CMD53_WRITE) {
    if (s->extension) {
      assert(s->fifo_addr >= 0x800 && s->fifo_addr + s->fifo_size == 0x1000);
      return;
    }
    // Identification is allowed to write ONLY the READ-address window.
    if (s->fifo_addr == 0x47d) {
      assert(s->fifo_size == 3);
      s->read_window = (uint32_t)s->fifo[0] << 8 | (uint32_t)s->fifo[1] << 16 |
                       (uint32_t)s->fifo[2] << 24;
    } else {
      assert(s->fifo_addr == 0x47c && s->fifo_size == 1);
      s->read_window = (s->read_window & ~255u) | s->fifo[0];
      assert(s->read_window == 0x40ecu);
    }
  }
}

static uint16_t read16(void *ctx, uint16_t off) {
  Fake *s = ctx;
  if (off == SDIO_REG_OPTION) {
    return s->regs[off / 2];
  }
  if (off == SDIO_REG_CLOCK) {
    return s->regs[off / 2] ^ (s->clock_readback_bad ? 1 : 0);
  }
  if (off == SDIO_REG_PORT) {
    return s->bad_host ? 0xffff : 0x100;
  }
  if (off == SDIO_REG_REVISION) {
    return 0x490c;
  }
  assert(off == SDIO_REG_FIFO && s->current_cmd == SDIO_CMD53_READ);
  assert(s->fifo_pos < s->fifo_size);
  if (!s->extension) {
    assert(s->fifo_size == 4 && s->read_window == 0x40ec);
  }
  uint16_t v = s->fifo[s->fifo_pos++];
  ++s->read_bytes;
  if (s->fifo_pos < s->fifo_size) {
    v |= (uint16_t)s->fifo[s->fifo_pos++] << 8;
    ++s->read_bytes;
  }
  fifo_done(s);
  return v;
}

static uint32_t read32(void *ctx, uint16_t off) {
  Fake *s = ctx;
  if (off == SDIO_REG_STATUS) {
    // The last FIFO access can precede the controller's completion signal.
    if (s->data_end_pending) {
      uint32_t status = s->status | SDIO_STAT_BUSY;
      s->data_end_pending = false;
      s->status |= SDIO_STAT_DATA_END;
      return status;
    }
    if (s->extension && s->transfer_error_phase &&
        ++s->transfer_status_reads == s->transfer_error_phase) {
      s->status |= 1u << 17;
      s->error_status = 0x100;
    }
    return s->busy_forever ? SDIO_STAT_BUSY : s->status;
  }
  if (off == SDIO_REG_RESPONSE) {
    return s->response;
  }
  assert(off == SDIO_REG_ERROR);
  return s->error_status;
}

static void command(Fake *s, uint16_t cmd) {
  assert(!s->radio_reset && s->selected);
  assert(s->regs[SDIO_REG_STOP / 2] == 0);
  assert(s->regs[SDIO_REG_CLOCK / 2] ==
         ((s->clock_steps == 3 ? SDIO_CLOCK_DIV16 : SDIO_CLOCK_DIV256) |
          SDIO_CLOCK_ENABLE));
  if (!s->width_host_writes) {
    assert(s->regs[SDIO_REG_OPTION / 2] & SDIO_OPTION_WIDTH1);
  }
  if (cmd == SDIO_CMD53_READ || cmd == SDIO_CMD53_WRITE) {
    assert(((s->card[7] & 3) == 2) ==
           !(s->regs[SDIO_REG_OPTION / 2] & SDIO_OPTION_WIDTH1));
  }
  assert(s->regs[SDIO_REG_DMA / 2] == 0 && s->regs[SDIO_REG_FIFO32 / 2] == 0);
  s->current_cmd = cmd;
  ++s->commands;
  assert(s->commands < 4096);
  s->status = SDIO_STAT_RESPONSE;
  s->transfer_status_reads = 0;
  s->response = 0;
  if (s->error_no_response) {
    s->status = 1u << 17;
    s->error_status = 0x100;
    return;
  }
  if (s->no_response) {
    s->status = 0;
    return;
  }
  switch (cmd) {
    case SDIO_CMD0:
      assert(s->arg == 0);
      break;
    case SDIO_CMD5:
      assert(s->arg == 0 || s->arg == (1u << 20));
      ++s->ocr_calls;
      s->response = s->ocr | ((s->arg && !s->ocr_never_ready) ? 1u << 31 : 0);
      break;
    case SDIO_CMD3:
      s->response = 0x00010000;
      break;
    case SDIO_CMD7:
      assert(s->arg == 0x00010000);
      break;
    case SDIO_CMD52: {
      unsigned fn = (s->arg >> 28) & 7u, addr = (s->arg >> 9) & 0x1ffffu;
      assert(fn == 0 && !(s->arg & (1u << 27)));
      assert(addr != 6); /* Never read write-only CCCR abort. */
      if (s->r5_error) {
        s->response = s->r5_error;
        break;
      }
      if (s->arg >> 31) {
        assert((s->width_test && (addr == 7 || addr == 8)) ||
               (addr == 2 && (uint8_t)s->arg == 2) ||
               (s->extension && addr == 0x110 && (uint8_t)s->arg == 128));
        if (s->width_test && addr == 7) {
          assert(!(s->card[8] & 0x20) && !s->width_host_writes);
          assert((uint8_t)s->arg == (uint8_t)((s->card[7] & ~3u) | 2u));
          ++s->width_card_writes;
          if (s->width_fault == 5) {
            s->cancel_tick = s->tick;
          }
          if (s->width_fault == 6) {
            s->no_response = true;
          }
        }
        if (s->width_test && addr == 8) {
          assert((uint8_t)s->arg == (s->card[8] & ~0x20u));
        }
        if (!((addr == 7 && s->width_fault == 2) ||
              (addr == 8 && s->width_fault == 4))) {
          s->card[addr] = (uint8_t)s->arg;
        }
        ++s->cmd52_writes;
      } else if (addr == 3 && s->card[2] == 2) {
        ++s->ready_reads;
        s->response = (!s->clock_ready_bad && !s->func_never_ready &&
                       s->ready_reads > s->ready_after)
                          ? 2
                          : 0;
      } else {
        s->response = s->card[addr];
      }
      break;
    }
    case SDIO_CMD53_READ:
    case SDIO_CMD53_WRITE:
      assert(((s->arg >> 28) & 7u) == 1 && (s->arg & (1u << 26)) &&
             !(s->arg & (1u << 27)));
      assert(s->regs[SDIO_REG_BLOCKS / 2] == 1);
      s->fifo_pos = 0;
      s->fifo_size = s->arg & 511u;
      s->fifo_addr = (s->arg >> 9) & 0x1ffffu;
      if (!s->fifo_size) {
        s->fifo_size = 512;
      }
      assert(s->fifo_size == s->regs[SDIO_REG_LENGTH / 2]);
      s->status |= SDIO_STAT_BUSY;
      if (cmd == SDIO_CMD53_READ) {
        assert(!(s->arg >> 31));
        if (s->extension) {
          assert(s->fifo_addr >= 0x800 &&
                 s->fifo_addr + s->fifo_size == 0x1000);
          for (unsigned i = 0; i < s->fifo_size; ++i) {
            s->fifo[i] = (uint8_t)(i * 7u);
          }
        } else {
          assert(s->fifo_addr == 0x474 && s->fifo_size == 4);
          for (unsigned i = 0; i < 4; ++i) {
            s->fifo[i] = (uint8_t)(s->chip >> (8 * i));
          }
        }
        if (!s->no_fifo) {
          s->status |= SDIO_STAT_RX;
        }
      } else {
        assert(s->arg >> 31);
        ++s->cmd53_writes;
        if (!s->no_fifo) {
          s->status |= SDIO_STAT_TX;
        }
      }
      break;
    default:
      assert(!"Unexpected command, especially CMD12 or memory write");
  }
}

static void write16(void *ctx, uint16_t off, uint16_t value) {
  Fake *s = ctx;
  assert(off < 0x110 && !(off & 1));
  s->regs[off / 2] = value;
  if (off == SDIO_REG_OPTION && s->width_test) {
    assert((s->card[7] & 3) == 2 && s->width_card_writes == 1 &&
           !s->width_host_writes);
    assert(!(s->card[8] & 0x20) && value == 0x40e9);
    ++s->width_host_writes;
    if (s->width_fault == 3) {
      s->regs[off / 2] |= SDIO_OPTION_WIDTH1;
    }
  }
  if (off == SDIO_REG_CLOCK && s->clock_test && value) {
    const uint16_t expected[] = {SDIO_CLOCK_DIV256,
                                 SDIO_CLOCK_DIV16,
                                 SDIO_CLOCK_DIV16 | SDIO_CLOCK_ENABLE};
    assert(s->clock_steps < 3 && value == expected[s->clock_steps++]);
    assert(!s->busy_forever && !(s->status & SDIO_STAT_BUSY));
  }
  if (off == SDIO_REG_ARG) {
    s->arg = (s->arg & 0xffff0000u) | value;
  }
  if (off == SDIO_REG_ARG + 2) {
    s->arg = (s->arg & 0xffffu) | ((uint32_t)value << 16);
  }
  if (off == SDIO_REG_STATUS) {
    s->status &= UINT32_C(0xffff0000) | value;
  }
  if (off == SDIO_REG_STATUS + 2) {
    assert(value & (SDIO_STAT_BUSY >> 16));
    s->status &= UINT32_C(0x0000ffff) | ((uint32_t)value << 16);
  }
  if (off == SDIO_REG_MASK || off == SDIO_REG_MASK + 2) {
    assert(value == UINT16_MAX);
  }
  if (off == SDIO_REG_RESET && !value) {
    s->status = 0;
    s->error_status = 0;
  }
  if (off == SDIO_REG_CMD) {
    command(s, value);
  }
  if (off == SDIO_REG_FIFO) {
    assert(s->current_cmd == SDIO_CMD53_WRITE && s->fifo_pos < s->fifo_size);
    s->fifo[s->fifo_pos++] = (uint8_t)value;
    ++s->write_bytes;
    if (s->fifo_pos < s->fifo_size) {
      s->fifo[s->fifo_pos++] = (uint8_t)(value >> 8);
      ++s->write_bytes;
    } else {
      assert(!(value & 0xff00u)); /* odd length padding never overreads */
    }
    fifo_done(s);
  }
}

static SdioError run(SdioResult *r) {
  SdioIo io = {&f,
               read16,
               read32,
               write16,
               ticks,
               service,
               stage,
               reset,
               select_radio,
               10};
  SdioError e = sdio_probe(&io, r);
  assert(r->error == e);
  if (!f.bad_host) {
    assert(r->quiesced && f.radio_reset && f.regs[SDIO_REG_CLOCK / 2] == 0);
    assert(r->elapsed_ticks <= SDIO_PROBE_MS * io.ticks_per_ms + 10 * f.step);
  }
  return e;
}

static void extension(const SdioLink *link, const SdioResult *id, void *ctx) {
  assert(id->identity_valid && id->chip_id_valid && !id->quiesced &&
         !f.radio_reset);
  f.extension = true;
  uint8_t buf[513];
  memset(buf, 0xa5, sizeof(buf));
  assert(link->transfer(link->ctx, true, 0x800, buf, 513) == SDIO_BAD_ARGUMENT);
  uint8_t block = 128;
  assert(link->direct(link->ctx, true, 0x110, &block) == SDIO_OK);
  const size_t sizes[] = {1, 3, 128, 129, 244, 256, 512};
  for (unsigned i = 0; i < sizeof(sizes) / sizeof(*sizes); ++i) {
    size_t n = sizes[i];
    assert(link->transfer(link->ctx, true, 0x1000 - (uint32_t)n, buf, n) ==
           SDIO_OK);
    assert(link->transfer(link->ctx, false, 0x1000 - (uint32_t)n, buf, n) ==
           SDIO_OK);
    for (unsigned j = 0; j < n; ++j) {
      assert(buf[j] == (uint8_t)(j * 7u));
    }
  }
  if (ctx) {
    f.no_response = true;
    assert(link->transfer(link->ctx, false, 0xf80, buf, 128) ==
           SDIO_RESPONSE_TIMEOUT);
  }
}

static void continuation_tests(void) {
  SdioResult r;
  for (unsigned fail = 0; fail < 2; ++fail) {
    defaults();
    SdioIo io = {&f,
                 read16,
                 read32,
                 write16,
                 ticks,
                 service,
                 stage,
                 reset,
                 select_radio,
                 10};
    assert(sdio_session(&io, &r, extension, fail ? &f : NULL) ==
           (fail ? SDIO_RESPONSE_TIMEOUT : SDIO_OK));
    assert(f.extension && r.quiesced && f.radio_reset &&
           !f.regs[SDIO_REG_CLOCK / 2]);
  }
}

static void transfer_wait_error(const SdioLink *link,
                                const SdioResult *id,
                                void *ctx) {
  unsigned scenario = *(unsigned *)ctx;
  f.extension = true;
  // The pre-command BUSY check uses the previous command's status; arm error
  // injection at CMD53 by using its response/FIFO/end/BUSY status-read order.
  f.transfer_error_phase = 1 + scenario % 4;
  f.transfer_status_reads = 100;
  uint32_t completed = id->data_commands_ok;
  uint32_t before = scenario < 4 ? id->pio_read_bytes : id->pio_write_bytes;
  uint8_t data[512] = {0};
  assert(link->transfer(link->ctx, scenario >= 4, 0xe00, data, sizeof(data)) ==
         SDIO_CONTROLLER_ERROR);
  uint32_t moved = scenario < 4 ? id->pio_read_bytes : id->pio_write_bytes;
  assert(moved - before == (scenario % 4 >= 2 ? sizeof(data) : 0));
  assert(id->data_commands_ok == completed && id->last_error_status == 0x100);
}

static void transfer_wait_errors(void) {
  for (unsigned scenario = 0; scenario < 8; ++scenario) {
    defaults();
    SdioResult result;
    SdioIo io = {&f,
                 read16,
                 read32,
                 write16,
                 ticks,
                 service,
                 stage,
                 reset,
                 select_radio,
                 10};
    assert(sdio_session(&io, &result, transfer_wait_error, &scenario) ==
           SDIO_CONTROLLER_ERROR);
    assert(result.quiesced && f.radio_reset && !f.regs[SDIO_REG_CLOCK / 2]);
  }
}

static void command_timing(const SdioLink *link,
                           const SdioResult *id,
                           void *ctx) {
  (void)ctx;
  assert(link->begin_service(link->ctx, 0));
  f.extension = true;
  uint8_t data[128] = {0};
  uint32_t completed = id->data_commands_ok;
  unsigned calls = f.service_calls;

  // A slow application callback (e.g. TLS verification) must finish before
  // the command timer starts. No callbacks may run inside the transaction.
  f.service_delay_ticks = 300 * link->ticks_per_ms;
  f.defer_data_end = true;
  assert(link->transfer(link->ctx, true, 0xf80, data, sizeof(data)) == SDIO_OK);
  assert(!f.data_end_pending && f.service_calls == calls + 1);
  f.defer_data_end = false;
  assert(id->data_commands_ok == completed + 1);

  // A missing completion still consumes the normal command budget, even
  // across timer wrap. The FIFO bytes alone do not count as success.
  f.tick = UINT32_MAX - 100;
  uint32_t start = f.tick;
  f.no_data_end = true;
  assert(link->transfer(link->ctx, true, 0xf80, data, sizeof(data)) ==
         SDIO_DATA_TIMEOUT);
  uint32_t elapsed = f.tick - start;
  assert(elapsed >= SDIO_COMMAND_MS * link->ticks_per_ms);
  assert(elapsed < (SDIO_COMMAND_MS + 1) * link->ticks_per_ms);
  assert(f.service_calls == calls + 2 && id->data_commands_ok == completed + 1);
}

static void clock_transition(const SdioLink *link,
                             const SdioResult *id,
                             void *ctx) {
  unsigned which = *(unsigned *)ctx;
  assert(id->stage == SDIO_STAGE_DONE && !id->data_clock_verified);
  f.clock_test = true;
  SdioError expected = SDIO_OK;
  if (which == 1) {
    f.busy_forever = true;
    expected = SDIO_BUSY_TIMEOUT;
  }
  if (which == 2) {
    f.cancel_tick = f.tick;
    expected = SDIO_CANCELLED;
  }
  if (which == 3) {
    f.clock_readback_bad = true;
    expected = SDIO_CLOCK_VERIFY;
  }
  if (which == 4) {
    f.no_response = true;
    expected = SDIO_RESPONSE_TIMEOUT;
  }
  if (which == 5) {
    f.clock_ready_bad = true;
    expected = SDIO_CLOCK_VERIFY;
  }
  if (which >= 6) {
    expected = SDIO_CLOCK_UNSUPPORTED;
  }
  assert(link->data_clock(link->ctx) == expected);
  assert(id->data_clock_verified == (which == 0));
  if (which == 0) {
    assert(id->data_clock_hz == 4189247 && id->cis_max_hz == 25000000);
    assert(link->data_clock(link->ctx) == SDIO_BAD_ARGUMENT);
    extension(link, id, NULL); /* bounded CMD53 reads/writes at the new clock */
  }
  if (which == 1 || which == 2 || which >= 6) {
    assert(f.clock_steps == 0);
  } else {
    assert(f.clock_steps == 3);
  }
}

static void clock_tests(void) {
  for (unsigned which = 0; which < 10; ++which) {
    defaults();
    f.card[0x1004] = 1;
    f.chip = 0x0d000001;
    if (which == 6) {
      f.chip = 0x02000001;
    }
    if (which == 7) {
      f.card[0x100b] = 0xb2; /* reserved TRAN_SPEED bit */
    }
    if (which == 8) {
      f.card[0x100b] = 0x08; /* 100kHz below requested clock */
    }
    if (which == 9) {
      f.card[8] |= 0x40; /* low speed card */
    }
    SdioResult r;
    SdioIo io = {&f,
                 read16,
                 read32,
                 write16,
                 ticks,
                 service,
                 stage,
                 reset,
                 select_radio,
                 10};
    SdioError e = sdio_session(&io, &r, clock_transition, &which);
    assert((e == SDIO_OK) == (which == 0));
    assert(r.quiesced && f.radio_reset && !f.regs[SDIO_REG_CLOCK / 2]);
  }
}

static void width_transition(const SdioLink *link,
                             const SdioResult *id,
                             void *ctx) {
  unsigned which = *(unsigned *)ctx;
  if (which != 8) {
    f.clock_test = true;
    assert(link->data_clock(link->ctx) == SDIO_OK);
  }
  f.width_test = true;
  f.width_fault = which;
  f.card[8] = (which == 1 || which == 4) ? 0x37 : 0x17;
  f.card[7] = (which == 1) ? 0x80 : 0;
  SdioError expected = SDIO_OK;
  if (which == 2 || which == 3 || which == 4) {
    expected = SDIO_WIDTH_VERIFY;
  }
  if (which == 5) {
    expected = SDIO_CANCELLED;
  }
  if (which == 6) {
    expected = SDIO_RESPONSE_TIMEOUT;
  }
  if (which == 7) {
    f.r5_error = 0x100;
    expected = SDIO_CARD_ERROR;
  }
  if (which >= 8) {
    expected = SDIO_WIDTH_UNSUPPORTED;
  }
  if (which == 9) {
    f.card[8] |= 0x40;
  }
  if (which == 10) {
    f.card[7] = 2;
  }
  if (which == 11) {
    f.card[4] = 2;
  }
  assert(link->data_width(link->ctx) == expected);
  assert(link->data_width(link->ctx) ==
         SDIO_BAD_ARGUMENT); /* failed too: no retry */
  assert(id->data_width_verified == (which < 2));
  if (which < 2) {
    assert(id->data_bus_width == 4 && id->data_option == 0x40e9);
    assert(id->width_bus_after == (which == 1 ? 0x82 : 2));
    assert(id->width_caps_after == 0x17);
    extension(link,
              id,
              NULL); /* actual CMD53 sizes1..512, odd/even, both widths agree */
  } else {
    assert(!f.width_host_writes || which == 3);
  }
}

static void width_tests(void) {
  for (unsigned which = 0; which < 12; ++which) {
    defaults();
    f.card[0x1004] = 1;
    f.chip = 0x0d000001;
    SdioResult r;
    SdioIo io = {&f,
                 read16,
                 read32,
                 write16,
                 ticks,
                 service,
                 stage,
                 reset,
                 select_radio,
                 10};
    SdioError e = sdio_session(&io, &r, width_transition, &which);
    assert((e == SDIO_OK) == (which < 2));
    assert(r.quiesced && f.radio_reset && !f.regs[SDIO_REG_CLOCK / 2]);
  }
}

static void finite_service_deadline(const SdioLink *link,
                                    const SdioResult *id,
                                    void *ctx) {
  (void)ctx;
  // The service budget includes the callback and can expire mid-command.
  assert(link->begin_service(link->ctx, 100));
  uint32_t start = f.tick;
  uint32_t commands = id->commands;
  f.service_delay_ticks = 90 * link->ticks_per_ms;
  f.no_response = true;
  uint8_t value = 0;
  assert(link->direct(link->ctx, false, 0, &value) == SDIO_PROBE_TIMEOUT);
  assert(id->commands == commands + 1);
  assert(f.tick - start == 100 * link->ticks_per_ms);
}

static void long_service(const SdioLink *link,
                         const SdioResult *id,
                         void *ctx) {
  (void)id;
  assert(!link->begin_service(link->ctx, SDIO_SERVICE_MAX_MS + 1));
  assert(link->begin_service(link->ctx, SDIO_SERVICE_MAX_MS));
  assert(!link->begin_service(link->ctx, SDIO_SERVICE_MAX_MS));
  f.tick += 600000u * 10;
  assert(!link->cancel(link->ctx)); /* Beyond old 60s cap. */
  uint8_t value = 0;
  if (ctx) {
    uint32_t t = f.tick;
    f.no_response = true;
    assert(link->direct(link->ctx, false, 0, &value) == SDIO_RESPONSE_TIMEOUT);
    assert(f.tick - t <
           (SDIO_COMMAND_MS + 10) * 10); /* Command deadline unchanged. */
  } else {
    f.tick += (SDIO_SERVICE_MAX_MS - 600000u) * 10;
    assert(link->cancel(link->ctx));
    assert(!link->begin_service(link->ctx, SDIO_SERVICE_MAX_MS));
    assert(link->direct(link->ctx, false, 0, &value) == SDIO_PROBE_TIMEOUT);
  }
}

static void persistent_service(const SdioLink *link,
                               const SdioResult *id,
                               void *ctx) {
  (void)id;
  (void)ctx;
  assert(link->begin_service(link->ctx, 0));
  assert(!link->begin_service(link->ctx, 0));
  for (unsigned i = 0; i < 100; ++i) {
    f.tick += 3600000u * 10;
    assert(!link->cancel(link->ctx));
  }
  uint8_t value = 0;
  uint32_t start = f.tick;
  f.no_response = true;
  assert(link->direct(link->ctx, false, 0, &value) == SDIO_RESPONSE_TIMEOUT);
  assert(f.tick - start < (SDIO_COMMAND_MS + 10) * 10);
}

static void service_tests(void) {
  defaults();
  SdioResult r;
  SdioIo io = {&f,
               read16,
               read32,
               write16,
               ticks,
               service,
               stage,
               reset,
               select_radio,
               10};
  assert(sdio_session(&io, &r, command_timing, NULL) == SDIO_DATA_TIMEOUT);
  assert(r.quiesced && f.radio_reset && !f.regs[SDIO_REG_CLOCK / 2]);
  defaults();
  assert(sdio_session(&io, &r, finite_service_deadline, NULL) ==
         SDIO_PROBE_TIMEOUT);
  assert(r.quiesced && f.radio_reset);
  defaults();
  f.tick = UINT32_MAX - 1000;
  assert(sdio_session(&io, &r, persistent_service, NULL) ==
         SDIO_RESPONSE_TIMEOUT);
  assert(r.quiesced && f.radio_reset);

  for (unsigned i = 0; i < 2; ++i) {
    defaults();
    f.tick = UINT32_MAX - 1000;
    SdioResult r;
    SdioIo io = {&f,
                 read16,
                 read32,
                 write16,
                 ticks,
                 service,
                 stage,
                 reset,
                 select_radio,
                 10};
    assert(sdio_session(&io, &r, long_service, i ? &f : NULL) ==
           (i ? SDIO_RESPONSE_TIMEOUT : SDIO_PROBE_TIMEOUT));
    assert(r.quiesced && f.radio_reset);
  }
}

static void arguments(void) {
  uint32_t arg = 0;
  assert(sdio_cmd52_arg(false, 0, 0x12345, 0, &arg) && arg == 0x2468a00);
  assert(sdio_cmd52_arg(true, 7, 0x1ffff, 0xa5, &arg) && arg == 0xf3fffea5);
  assert(!sdio_cmd52_arg(true, 8, 0, 0, &arg));
  assert(!sdio_cmd52_arg(false, 0, 0, 1, &arg));
  assert(!sdio_cmd52_arg(false, 0, 0x20000, 0, &arg));
  assert(!sdio_cmd52_arg(false, 0, 0, 0, NULL));
  assert(sdio_cmd53_arg(false, 1, 0x474, true, 4, &arg) && arg == 0x1408e804);
  assert(sdio_cmd53_arg(true, 1, 0x800, true, 512, &arg) && (arg & 511) == 0);
  assert(!sdio_cmd53_arg(false, 1, 0x1ffff, true, 2, &arg));
  assert(sdio_cmd53_arg(false, 1, 0x1ffff, false, 512, &arg));
  assert(!sdio_cmd53_arg(false, 8, 0, false, 1, &arg));
  assert(!sdio_cmd53_arg(false, 1, 0, false, 0, &arg));
  assert(!sdio_cmd53_arg(false, 1, 0, false, 513, &arg));
}

static void cis_empty_tuple_regression(void) {
  SdioResult r;
  // Synthetic reconstruction, NOT a hardware CIS dump. M1-001 decoded
  // 0271:0201 and F0 block size 2048 before rejecting length=0 at 0x1027.
  // Calico skips unhandled tuples even when their length is zero.
  defaults();
  f.card[0x1004] = 1;
  f.card[0x100a] = 8;
  memset(f.card + 0x100c, 0, 0x1d);
  f.card[0x100c] = 0x15;
  f.card[0x100d] = 24; /* skipped string tuple */
  f.card[0x1026] = 0x14;
  f.card[0x1027] = 0;
  f.card[0x1028] = 0xff;
  assert(run(&r) == SDIO_OK);
  assert(r.vendor == 0x271 && r.device == 0x201 &&
         r.function0_max_block == 2048);
  assert(r.identity_valid && r.chip_id_valid && r.data_commands_ok == 3);
  assert(r.cis_empty_tuples == 1 && r.cis_first_empty_address == 0x1026 &&
         r.cis_first_empty_id == 0x14);
  assert(r.cis_tuple_count == 5 && r.cis_tuple_address == 0x1028 &&
         r.cis_tuple_id == 0xff);
  assert(r.cis_tuple_id_valid && !r.cis_tuple_length_valid);

  // An empty extension before MANFID must not terminate the chain or bypass
  // required identity. Each header advances even though it has no body.
  defaults();
  memmove(f.card + 0x1004, f.card + 0x1000, 13);
  f.card[0x1000] = 0x14;
  f.card[0x1001] = 0;
  f.card[0x1002] = 0x7e;
  f.card[0x1003] = 0;
  assert(run(&r) == SDIO_OK && r.cis_empty_tuples == 2 && r.identity_valid &&
         r.chip_id_valid);
  assert(r.cis_first_empty_address == 0x1000 && r.cis_first_empty_id == 0x14);

  for (unsigned id = 0x20; id <= 0x22; id += 2) {
    defaults();
    f.card[0x1000] = (uint8_t)id;
    f.card[0x1001] = 0;
    assert(run(&r) == SDIO_CIS_FORMAT && !f.cmd52_writes && !f.cmd53_writes);
    assert(r.cis_tuple_address == 0x1000 && r.cis_tuple_id == id);
    assert(r.cis_tuple_length_valid && r.cis_tuple_length == 0);
  }
  defaults();
  f.card[0x1000] = 0x14;
  f.card[0x1001] = 0;
  f.card[0x1002] = 0xff;
  assert(run(&r) == SDIO_NO_MANFID && !f.cmd52_writes);
  defaults();
  for (unsigned i = 0; i < 2 * SDIO_CIS_TUPLES; i += 2) {
    f.card[0x1000 + i] = 0x14;
    f.card[0x1001 + i] = 0;
  }
  assert(run(&r) == SDIO_CIS_LIMIT && r.cis_empty_tuples == SDIO_CIS_TUPLES &&
         !f.cmd52_writes);

  // 0xff link ends the chain without reading 255 bytes; identity still needed.
  defaults();
  f.card[0x100c] = 0x14;
  f.card[0x100d] = 0xff;
  assert(run(&r) == SDIO_OK && r.cis_tuple_length_valid &&
         r.cis_tuple_length == 0xff);
  defaults();
  f.card[0x1000] = 0x14;
  f.card[0x1001] = 0xff;
  assert(run(&r) == SDIO_NO_MANFID && !f.cmd52_writes);

  // Header at final byte: reject before fetching its out-of-budget length.
  defaults();
  const unsigned offsets[] = {0, 256, 512, 768};
  for (unsigned i = 0; i < 4; ++i) {
    f.card[0x1000 + offsets[i]] = 0x7e;
    f.card[0x1001 + offsets[i]] = i == 3 ? 253 : 254;
  }
  f.card[0x13ff] = 0x14;
  assert(run(&r) == SDIO_CIS_LIMIT && (r.last_arg >> 9) == 0x13ff &&
         !r.cis_tuple_length_valid);
}

int main(void) {
  transfer_wait_errors();
  SdioResult r;
  arguments();
  continuation_tests();
  clock_tests();
  width_tests();
  service_tests();
  cis_empty_tuple_regression();
  defaults();
  assert(run(&r) == SDIO_OK);
  assert(r.vendor == 0x271 && r.device == 0x200 && r.revision == 0x11 &&
         r.rca == 1);
  assert(r.chip_id == f.chip && r.chip_id_valid && r.identity_valid);
  assert(r.data_commands_ok == 3 && r.pio_read_bytes == 4 &&
         r.pio_write_bytes == 4);
  assert(f.write_bytes == 4 && f.read_bytes == 4 && f.cmd52_writes == 1);
  defaults();
  f.card[0x1004] = 1;
  f.tick = UINT32_MAX - 500;
  f.ready_after = 2;
  assert(run(&r) == SDIO_OK && r.device == 0x201 &&
         f.ready_reads == 3); /* clock wrap */
  defaults();
  f.bad_host = true;
  assert(run(&r) == SDIO_NO_CONTROLLER && !f.radio_asserts && !f.commands);
  defaults();
  f.busy_forever = true;
  assert(run(&r) == SDIO_BUSY_TIMEOUT && !f.commands);
  defaults();
  f.no_response = true;
  assert(run(&r) == SDIO_RESPONSE_TIMEOUT);
  defaults();
  f.error_no_response = true;
  assert(run(&r) == SDIO_CONTROLLER_ERROR && r.last_error_status == 0x100);
  defaults();
  f.cancel_tick = 200;
  assert(run(&r) == SDIO_CANCELLED && !f.commands);
  defaults();
  f.ocr_never_ready = true;
  assert(run(&r) == SDIO_OCR_TIMEOUT && f.ocr_calls <= 101);
  defaults();
  f.ocr = 0;
  assert(run(&r) == SDIO_BAD_OCR && !f.cmd52_writes);
  defaults();
  f.stale_reset = true;
  f.card[2] = 2;
  assert(run(&r) == SDIO_NOT_RESET);
  defaults();
  f.card[0x1002] = 0x99;
  assert(run(&r) == SDIO_UNSUPPORTED_CARD && !f.cmd52_writes &&
         !f.cmd53_writes);
  defaults();
  f.card[0x1004] = 0x22;
  assert(run(&r) == SDIO_UNSUPPORTED_CARD && !f.cmd52_writes);
  defaults();
  f.func_never_ready = true;
  assert(run(&r) == SDIO_FUNCTION_TIMEOUT && !f.cmd53_writes);
  defaults();
  f.no_fifo = true;
  assert(run(&r) == SDIO_FIFO_TIMEOUT && r.pio_write_bytes == 0);
  defaults();
  f.no_data_end = true;
  assert(run(&r) == SDIO_DATA_TIMEOUT && r.pio_write_bytes == 3 &&
         r.data_commands_ok == 0);
  defaults();
  f.chip = 0;
  assert(run(&r) == SDIO_BAD_CHIP_ID && !r.chip_id_valid);
  defaults();
  f.chip = UINT32_MAX;
  assert(run(&r) == SDIO_BAD_CHIP_ID);
  for (unsigned bit = 0; bit < 16; ++bit) {
    if ((1u << bit) & 0xcb00u) {
      defaults();
      f.r5_error = 1u << bit;
      assert(run(&r) == SDIO_CARD_ERROR && !f.cmd52_writes);
    }
  }
  defaults();
  f.card[11] = 2;
  assert(run(&r) == SDIO_CIS_RANGE);
  defaults();
  f.card[0x1001] = 3;
  assert(run(&r) == SDIO_CIS_FORMAT);
  defaults();
  memcpy(f.card + 0x1006, f.card + 0x1000, 6);
  assert(run(&r) == SDIO_CIS_FORMAT); /* duplicate */
  defaults();
  f.card[0x1000] = 0xff;
  assert(run(&r) == SDIO_NO_MANFID);
  defaults();
  memset(f.card + 0x1000, 0, 1024);
  assert(run(&r) == SDIO_CIS_LIMIT); /* NULL loop */
  defaults();
  memset(f.card + 0x1000, 0x7e, 1024);
  assert(run(&r) == SDIO_CIS_LIMIT);
  defaults();
  f.card[9] = 0xfe;
  f.card[10] = 0xff;
  f.card[11] = 1;
  f.card[0x1fffe] = 0x20;
  f.card[0x1ffff] = 4;
  assert(run(&r) == SDIO_CIS_RANGE);
  defaults();
  f.card[9] = 0xff;
  f.card[10] = 0xff;
  f.card[11] = 1;
  f.card[0x1ffff] = 0xff;
  assert(run(&r) == SDIO_NO_MANFID); /* END needs no second byte */
  defaults();
  f.step = 500;
  assert(run(&r) == SDIO_PROBE_TIMEOUT);
  assert(sdio_probe(NULL, &r) == SDIO_BAD_INTERFACE &&
         sdio_probe(NULL, NULL) == SDIO_BAD_INTERFACE);
  uint32_t seed = 0x9f87320u;
  for (unsigned n = 0; n < 5000; ++n) {
    defaults();
    for (unsigned i = 0; i < 512; ++i) {
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      f.card[0x1000 + i] = (uint8_t)seed;
    }
    assert(run(&r) !=
           SDIO_OK); /* no valid allowlisted identity in this corpus */
    assert(!f.cmd52_writes && !f.cmd53_writes);
  }
  puts(
      "SDIO HOST_TESTED: native probe logic, deadlines/cancel, W0C, FIFO, "
      "identity guard, CIS + 5000 fuzz cases");
  return 0;
}
