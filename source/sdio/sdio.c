/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright fincs, devkitPro (Calico reference algorithms, ZPL-2.1).
 * Modified/reimplemented for firmftp 2026-10-06: synchronous bounded polling,
 * cancellation, validated CIS, one-bit clock, identification-only allowlist.
 * Attribution and original license: licenses/calico.txt, docs/M1-SDIO.md.
 */
#include "sdio.h"
#include "sdio_tmio_regs.h"
#include <string.h>

typedef struct {
  const SdioIo *io;
  SdioResult *result;
  uint32_t start;
  uint32_t deadline_start;
  uint32_t limit_ms;
  bool serving;
} Probe;

static uint16_t read_register16(Probe *probe, uint16_t offset) {
  return probe->io->read16(probe->io->ctx, offset);
}

static uint32_t read_register32(Probe *probe, uint16_t offset) {
  return probe->io->read32(probe->io->ctx, offset);
}

static void write_register16(Probe *probe, uint16_t offset, uint16_t value) {
  probe->io->write16(probe->io->ctx, offset, value);
}

static void write_register32(Probe *probe, uint16_t offset, uint32_t value) {
  // Calico tmio_regs.h documents corruption on 32-bit TMIO writes.
  // Even logical word registers use two ordered 16-bit writes, low first.
  write_register16(probe, offset, (uint16_t)value);
  write_register16(probe, offset + 2, (uint16_t)(value >> 16));
}

static uint32_t now(Probe *probe) {
  return probe->io->ticks(probe->io->ctx);
}

static bool elapsed(Probe *probe, uint32_t start, uint32_t ms) {
  return (uint32_t)(now(probe) - start) >= ms * probe->io->ticks_per_ms;
}

static SdioError check_deadline(Probe *probe) {
  return probe->limit_ms &&
                 elapsed(probe, probe->deadline_start, probe->limit_ms)
             ? SDIO_PROBE_TIMEOUT
             : SDIO_OK;
}

static SdioError check(Probe *probe) {
  if (probe->io->service(probe->io->ctx)) {
    return SDIO_CANCELLED;
  }
  return check_deadline(probe);
}

static void stage(Probe *probe, SdioStage s) {
  probe->result->stage = s;
  probe->io->stage(probe->io->ctx, s);
}

static SdioError delay(Probe *probe, uint32_t ms) {
  uint32_t start = now(probe);
  while (!elapsed(probe, start, ms)) {
    SdioError error = check(probe);
    if (error) {
      return error;
    }
  }
  return check(probe);
}

static void snapshot(Probe *probe) {
  // Known-safe controller status/error/response registers only. No FIFO dump.
  probe->result->last_status = read_register32(probe, SDIO_REG_STATUS);
  probe->result->last_error_status = read_register32(probe, SDIO_REG_ERROR);
  probe->result->last_response = read_register32(probe, SDIO_REG_RESPONSE);
}

static SdioError wait_status(Probe *probe,
                             uint32_t start,
                             uint32_t mask,
                             bool set,
                             SdioError timeout,
                             bool inspect_errors) {
  for (;;) {
    // Only poll the controller and timers while the bus is in use.
    SdioError error = check_deadline(probe);
    if (error) {
      return error;
    }
    uint32_t status = read_register32(probe, SDIO_REG_STATUS);
    if (inspect_errors && (status & SDIO_STAT_ERRORS)) {
      return SDIO_CONTROLLER_ERROR;
    }
    if (((status & mask) != 0) == set) {
      return SDIO_OK;
    }
    if (elapsed(probe, start, SDIO_COMMAND_MS)) {
      return timeout;
    }
  }
}

bool sdio_cmd52_arg(bool write,
                    unsigned function,
                    uint32_t address,
                    uint8_t value,
                    uint32_t *argument) {
  if (!argument || function > 7 || address > 0x1ffffu || (!write && value)) {
    return false;
  }
  *argument = (write ? UINT32_C(0x80000000) : 0) | ((uint32_t)function << 28) |
              (address << 9) | value;
  return true;
}

bool sdio_cmd53_arg(bool write,
                    unsigned function,
                    uint32_t address,
                    bool increment,
                    size_t bytes,
                    uint32_t *argument) {
  if (!argument || function > 7 || address > 0x1ffffu || !bytes ||
      bytes > 512 || (increment && bytes > 0x20000u - address)) {
    return false;
  }
  *argument = (write ? UINT32_C(0x80000000) : 0) | ((uint32_t)function << 28) |
              (increment ? UINT32_C(0x04000000) : 0) | (address << 9) |
              ((uint32_t)bytes & 511u);
  return true; /* Byte mode only. 512 is encoded as zero. */
}

static SdioError transact(Probe *probe,
                          uint16_t command,
                          uint32_t argument,
                          uint8_t *buffer,
                          size_t size) {
  SdioResult *probe_result = probe->result;
  // The application callback can run a TLS handshake step or render a frame.
  // Finish it before starting the shared BUSY/response/FIFO/DATA_END budget.
  SdioError error = check(probe);
  if (error) {
    return error;
  }
  uint32_t start = now(probe);
  error = wait_status(
      probe, start, SDIO_STAT_BUSY, false, SDIO_BUSY_TIMEOUT, false);
  if (error) {
    snapshot(probe);
    return error;
  }
  probe_result->last_command = command;
  probe_result->last_arg = argument;
  // W0C, never RMW. Keep CMD_BUSY set in acknowledgment writes (donor rule).
  write_register32(probe, SDIO_REG_STATUS, SDIO_STAT_BUSY);
  write_register16(
      probe, SDIO_REG_STOP, 0); /* No automatic CMD12, including CMD53. */
  write_register16(probe, SDIO_REG_BLOCKS, 1);
  write_register16(probe, SDIO_REG_LENGTH, (uint16_t)size);
  write_register32(probe, SDIO_REG_ARG, argument);
  ++probe_result->commands;
  write_register16(probe, SDIO_REG_CMD, command);
  error = wait_status(
      probe, start, SDIO_STAT_RESPONSE, true, SDIO_RESPONSE_TIMEOUT, true);
  if (error) {
    goto done;
  }
  probe_result->last_response = read_register32(probe, SDIO_REG_RESPONSE);
  if ((command == SDIO_CMD52 || command == SDIO_CMD53_READ ||
       command == SDIO_CMD53_WRITE) &&
      (probe_result->last_response & 0xcb00u)) {
    error = SDIO_CARD_ERROR;
    goto done;
  }
  if (command == SDIO_CMD3 && (probe_result->last_response & 0xe000u)) {
    error = SDIO_CARD_ERROR;
    goto done;
  }
  if (command == SDIO_CMD7 &&
      (probe_result->last_response & UINT32_C(0x80c80000))) {
    error = SDIO_CARD_ERROR;
    goto done;
  }
  if (size) {
    bool read = command == SDIO_CMD53_READ;
    uint32_t bit = read ? SDIO_STAT_RX : SDIO_STAT_TX;
    error = wait_status(probe, start, bit, true, SDIO_FIFO_TIMEOUT, true);
    if (error) {
      goto done;
    }
    // Ack only this FIFO indication before service, preserving DATA_END.
    write_register32(probe, SDIO_REG_STATUS, ~bit);
    for (size_t i = 0; i < size; i += 2) {
      if (read) {
        uint16_t v = read_register16(probe, SDIO_REG_FIFO);
        buffer[i] = (uint8_t)v;
        if (i + 1 < size) {
          buffer[i + 1] = (uint8_t)(v >> 8);
        }
      } else {
        uint16_t v = buffer[i];
        if (i + 1 < size) {
          v |= (uint16_t)buffer[i + 1] << 8;
        }
        write_register16(probe, SDIO_REG_FIFO, v);
      }
    }
    if (read) {
      probe_result->pio_read_bytes += (uint32_t)size;
    } else {
      probe_result->pio_write_bytes += (uint32_t)size;
    }
    error = wait_status(
        probe, start, SDIO_STAT_DATA_END, true, SDIO_DATA_TIMEOUT, true);
    if (error) {
      goto done;
    }
  }
  error =
      wait_status(probe, start, SDIO_STAT_BUSY, false, SDIO_BUSY_TIMEOUT, true);
  if (!error && size) {
    ++probe_result->data_commands_ok;
  }
done:
  snapshot(probe);
  return error;
}

static SdioError direct(
    Probe *probe, bool write, unsigned fn, uint32_t addr, uint8_t *value) {
  uint32_t arg;
  if (!sdio_cmd52_arg(write, fn, addr, write ? *value : 0, &arg)) {
    return SDIO_BAD_ARGUMENT;
  }
  SdioError error = transact(probe, SDIO_CMD52, arg, NULL, 0);
  if (!error) {
    if (write) {
      ++probe->result->direct_write_bytes;
    } else {
      *value = (uint8_t)probe->result->last_response;
      ++probe->result->direct_read_bytes;
    }
  }
  return error;
}

static SdioError read_bytes(Probe *probe,
                            uint32_t addr,
                            uint8_t *data,
                            size_t n) {
  if (addr > 0x1ffffu || n > 0x20000u - addr) {
    return SDIO_CIS_RANGE;
  }
  for (size_t i = 0; i < n; ++i) {
    SdioError error = direct(probe, false, 0, addr + (uint32_t)i, data + i);
    if (error) {
      return error;
    }
  }
  return SDIO_OK;
}

static uint16_t le16(const uint8_t *p) {
  return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static uint32_t le24(const uint8_t *p) {
  return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
}

static SdioError read_cis(Probe *probe) {
  SdioResult *probe_result = probe->result;
  uint32_t addr = probe_result->common_cis, start = addr;
  bool manfid = false, funce = false;
  if (addr < 0x1000u || addr > 0x1ffffu) {
    return SDIO_CIS_RANGE;
  }
  for (unsigned tuples = 0; tuples < SDIO_CIS_TUPLES; ++tuples) {
    if (addr - start >= SDIO_CIS_BYTES) {
      return SDIO_CIS_LIMIT;
    }
    uint8_t id, len, data[4];
    probe_result->cis_tuple_address = addr;
    probe_result->cis_tuple_id_valid = probe_result->cis_tuple_length_valid =
        false;
    probe_result->cis_tuple_id = probe_result->cis_tuple_length = 0;
    SdioError error = read_bytes(probe, addr++, &id, 1);
    if (error) {
      return error;
    }
    probe_result->cis_tuple_id = id;
    probe_result->cis_tuple_id_valid = true;
    ++probe_result->cis_tuple_count;
    if (id == 0xff) {
      return manfid ? SDIO_OK : SDIO_NO_MANFID;
    }
    if (id == 0) {
      continue; /* NULL is one byte, END has no length byte. */
    }
    if (addr - start >= SDIO_CIS_BYTES) {
      return SDIO_CIS_LIMIT;
    }
    error = read_bytes(probe, addr++, &len, 1);
    if (error) {
      return error;
    }
    probe_result->cis_tuple_length = len;
    probe_result->cis_tuple_length_valid = true;
    // A 0xff link also ends the chain (pinned Linux sdio_read_cis).
    // Empty unhandled tuples are legal to skip, as in pinned Calico.
    // Both header bytes were consumed, so len=0 still makes progress.
    // Required MANFID/FUNCE data retains its minimum-length check below.
    if (len == 0xff) {
      return manfid ? SDIO_OK : SDIO_NO_MANFID;
    }
    if (!len) {
      if (!probe_result->cis_empty_tuples) {
        probe_result->cis_first_empty_address = probe_result->cis_tuple_address;
        probe_result->cis_first_empty_id = id;
      }
      ++probe_result->cis_empty_tuples;
    }
    if (addr > 0x20000u || len > 0x20000u - addr) {
      return SDIO_CIS_RANGE;
    }
    if (addr - start > SDIO_CIS_BYTES ||
        len > SDIO_CIS_BYTES - (addr - start)) {
      return SDIO_CIS_LIMIT;
    }
    if (id == 0x20 || id == 0x22) {
      if (len < 4 || (id == 0x20 ? manfid : funce)) {
        return SDIO_CIS_FORMAT;
      }
      error = read_bytes(probe, addr, data, 4);
      if (error) {
        return error;
      }
      if (id == 0x20) {
        probe->result->vendor = le16(data);
        probe->result->device = le16(data + 2);
        manfid = true;
      } else {
        if (data[0] != 0) {
          return SDIO_CIS_FORMAT;
        }
        probe->result->function0_max_block = le16(data + 1);
        funce = true;
        // Calico tmioDecodeTranSpeed: SD TRAN_SPEED unit/multiplier.
        // Reserved bit/unit and zero multiplier are unsupported.
        static const uint16_t units[] = {10, 100, 1000, 10000};
        static const uint8_t mult[] = {
            0, 10, 12, 13, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 70, 80};
        probe_result->cis_speed = data[3];
        if (!(data[3] & 0x80) && (data[3] & 7) < 4) {
          probe_result->cis_max_hz =
              1000u * units[data[3] & 7] * mult[(data[3] >> 3) & 15];
        }
      }
    }
    addr += len;
  }
  return SDIO_CIS_LIMIT;
}

static SdioError identify(Probe *probe) {
  SdioResult *probe_result = probe->result;
  stage(probe, SDIO_STAGE_IDLE);
  SdioError error = transact(probe, SDIO_CMD0, 0, NULL, 0);
  if (error) {
    return error;
  }
  stage(probe, SDIO_STAGE_OCR);
  error = transact(probe, SDIO_CMD5, 0, NULL, 0);
  if (error) {
    return error;
  }
  probe_result->ocr = probe_result->last_response;
  if (!(probe_result->ocr & (1u << 20))) {
    return SDIO_BAD_OCR;
  }
  uint32_t start = now(probe);
  for (unsigned tries = 0;; ++tries) {
    error = transact(probe, SDIO_CMD5, 1u << 20, NULL, 0);
    if (error) {
      return error;
    }
    probe_result->ocr = probe_result->last_response;
    if (probe_result->ocr & (1u << 31)) {
      break;
    }
    if (tries >= 99 || elapsed(probe, start, 1000)) {
      return SDIO_OCR_TIMEOUT;
    }
    error = delay(probe, 10);
    if (error) {
      return error;
    }
  }
  probe_result->num_functions = (probe_result->ocr >> 28) & 7u;
  if (!probe_result->num_functions || !(probe_result->ocr & (1u << 20)) ||
      (probe_result->ocr & (1u << 27))) {
    return SDIO_BAD_OCR;
  }
  stage(probe, SDIO_STAGE_RCA);
  error = transact(probe, SDIO_CMD3, 0, NULL, 0);
  if (error) {
    return error;
  }
  probe_result->rca = probe_result->last_response >> 16;
  if (!probe_result->rca) {
    return SDIO_BAD_RCA;
  }
  stage(probe, SDIO_STAGE_SELECT);
  error =
      transact(probe, SDIO_CMD7, (uint32_t)probe_result->rca << 16, NULL, 0);
  if (error) {
    return error;
  }
  stage(probe, SDIO_STAGE_CCCR);
  uint8_t cccr[9] = {0};
  error = read_bytes(probe, 0, cccr, 5);
  if (error) {
    return error;
  }
  // Do not read the write-only abort register at 0x06.
  error = read_bytes(probe, 7, cccr + 7, 2);
  if (error) {
    return error;
  }
  probe_result->revision = cccr[0];
  probe_result->sd_revision = cccr[1];
  probe_result->io_enable = cccr[2];
  probe_result->io_ready = cccr[3];
  probe_result->irq_enable = cccr[4];
  probe_result->bus_interface = cccr[7];
  probe_result->capabilities = cccr[8];
  // Cold reset is a hypothesis tested by this readback, not a loader
  // assumption.
  if (probe_result->io_enable || probe_result->irq_enable ||
      (probe_result->bus_interface & 3u)) {
    return SDIO_NOT_RESET;
  }
  uint8_t b[3];
  error = read_bytes(probe, 9, b, 3);
  if (error) {
    return error;
  }
  probe_result->common_cis = le24(b);
  stage(probe, SDIO_STAGE_CIS);
  error = read_cis(probe);
  if (error) {
    return error;
  }
  stage(probe, SDIO_STAGE_FBR);
  for (unsigned i = 0; i < probe_result->num_functions; ++i) {
    uint32_t base = (i + 1u) * 0x100u;
    SdioFunction *f = &probe_result->functions[i];
    error = read_bytes(probe, base, b, 2);
    if (error) {
      return error;
    }
    f->interface_code = b[0] & 15u;
    f->extended_interface = b[1];
    error = read_bytes(probe, base + 9, b, 3);
    if (error) {
      return error;
    }
    f->cis = le24(b);
    if (f->cis < 0x1000u || f->cis > 0x1ffffu) {
      return SDIO_CIS_RANGE;
    }
    error = read_bytes(probe, base + 0x10, b, 2);
    if (error) {
      return error;
    }
    f->block_size = le16(b);
  }
  probe_result->identity_valid = true;
  // Only these donor-supported families have the reviewed diagnostic window.
  // Unsupported identities stop before enabling a function or writing it.
  if (probe_result->vendor != 0x0271 ||
      (probe_result->device != 0x0200 && probe_result->device != 0x0201) ||
      probe_result->num_functions != 1) {
    return SDIO_UNSUPPORTED_CARD;
  }
  stage(probe, SDIO_STAGE_FUNCTION);
  uint8_t enable = 2;
  error = direct(probe, true, 0, 2, &enable);
  if (error) {
    return error;
  }
  start = now(probe);
  for (unsigned tries = 0;; ++tries) {
    error = direct(probe, false, 0, 3, &probe_result->io_ready);
    if (error) {
      return error;
    }
    if (probe_result->io_ready & 2u) {
      break;
    }
    if (tries >= 99 || elapsed(probe, start, 1000)) {
      return SDIO_FUNCTION_TIMEOUT;
    }
    error = delay(probe, 10);
    if (error) {
      return error;
    }
  }
  error = direct(probe, false, 0, 2, &probe_result->io_enable);
  if (error) {
    return error;
  }
  if (probe_result->io_enable != 2) {
    return SDIO_NOT_RESET;
  }
  stage(probe, SDIO_STAGE_CHIP);
  // Calico ar6kDevReadRegDiag: set upper address bytes, trigger read with
  // LSB last, read window data. Fixed target CHIP_ID register 0x000040ec.
  // This writes only the volatile READ-address window, never target memory.
  uint8_t upper[3] = {0x40, 0, 0}, lower[1] = {0xec}, chip[4] = {0};
  uint32_t arg;
  if (!sdio_cmd53_arg(true, 1, 0x47d, true, 3, &arg)) {
    return SDIO_BAD_ARGUMENT;
  }
  error = transact(probe, SDIO_CMD53_WRITE, arg, upper, 3);
  if (error) {
    return error;
  }
  if (!sdio_cmd53_arg(true, 1, 0x47c, true, 1, &arg)) {
    return SDIO_BAD_ARGUMENT;
  }
  error = transact(probe, SDIO_CMD53_WRITE, arg, lower, 1);
  if (error) {
    return error;
  }
  if (!sdio_cmd53_arg(false, 1, 0x474, true, 4, &arg)) {
    return SDIO_BAD_ARGUMENT;
  }
  error = transact(probe, SDIO_CMD53_READ, arg, chip, 4);
  if (error) {
    return error;
  }
  probe_result->chip_id = le24(chip) | (uint32_t)chip[3] << 24;
  if (probe_result->chip_id == 0 || probe_result->chip_id == UINT32_MAX) {
    return SDIO_BAD_CHIP_ID;
  }
  probe_result->chip_id_valid =
      true; /* An observation, not a firmware/profile match. */
  return SDIO_OK;
}

static SdioError link_transfer(
    void *ctx, bool write, uint32_t address, uint8_t *buf, size_t n) {
  Probe *probe = ctx;
  uint32_t arg;
  if (!buf || !sdio_cmd53_arg(write, 1, address, true, n, &arg)) {
    return SDIO_BAD_ARGUMENT;
  }
  SdioError error =
      transact(probe, write ? SDIO_CMD53_WRITE : SDIO_CMD53_READ, arg, buf, n);
  if (error) {
    probe->result->error = error;
  }
  return error;
}

static SdioError link_direct(void *ctx,
                             bool write,
                             uint32_t address,
                             uint8_t *value) {
  Probe *probe = ctx;
  if (!value) {
    return SDIO_BAD_ARGUMENT;
  }
  SdioError error = direct(probe, write, 0, address, value);
  if (error) {
    probe->result->error = error;
  }
  return error;
}

static uint32_t link_ticks(void *ctx) {
  return now(ctx);
}

static bool link_cancel(void *ctx) {
  Probe *probe = ctx;
  SdioError error = check(probe);
  if (error) {
    probe->result->error = error;
  }
  return error != SDIO_OK;
}

static SdioError link_data_clock(void *ctx) {
  Probe *probe = ctx;
  SdioResult *probe_result = probe->result;
  if (probe_result->data_clock_verified || probe_result->data_clock_reg) {
    return SDIO_BAD_ARGUMENT;
  }
  stage(probe, SDIO_STAGE_DATA_CLOCK);
  SdioError error = check(probe);
  if (error) {
    goto failed;
  }
  // No arbitrary frequency setter. Full profile is validated by radio bootstrap
  // before this callback; independently gate the physical identity and CIS
  // here.
  if (!probe_result->identity_valid || !probe_result->chip_id_valid ||
      probe_result->vendor != 0x271 || probe_result->device != 0x201 ||
      probe_result->chip_id != 0x0d000001 ||
      (probe_result->capabilities & 0x40) ||
      probe_result->cis_max_hz < SDIO_CLOCK_HZ / 16u) {
    error = SDIO_CLOCK_UNSUPPORTED;
    goto failed;
  }
  error = wait_status(
      probe, now(probe), SDIO_STAT_BUSY, false, SDIO_BUSY_TIMEOUT, true);
  if (error) {
    goto failed;
  }
  // Calico tmio.c: disable old clock, replace divider, enable new clock.
  // We own all clock bits and leave power-save/high-speed/width unchanged.
  write_register16(probe, SDIO_REG_CLOCK, SDIO_CLOCK_DIV256);
  write_register16(probe, SDIO_REG_CLOCK, SDIO_CLOCK_DIV16);
  write_register16(probe, SDIO_REG_CLOCK, SDIO_CLOCK_DIV16 | SDIO_CLOCK_ENABLE);
  probe_result->data_clock_reg = read_register16(probe, SDIO_REG_CLOCK);
  probe_result->data_clock_hz = SDIO_CLOCK_HZ / 16u;
  if (probe_result->data_clock_reg != (SDIO_CLOCK_DIV16 | SDIO_CLOCK_ENABLE)) {
    error = SDIO_CLOCK_VERIFY;
    goto failed;
  }
  uint8_t enable = 0, ready = 0;
  error = direct(probe, false, 0, 2, &enable);
  if (error) {
    goto failed;
  }
  error = direct(probe, false, 0, 3, &ready);
  if (error) {
    goto failed;
  }
  if (enable != 2 || ready != 2) {
    error = SDIO_CLOCK_VERIFY;
    goto failed;
  }
  probe_result->data_clock_verified = true;
  stage(probe, SDIO_STAGE_DONE);
  return SDIO_OK;
failed:
  snapshot(probe);
  probe_result->error = error;
  return error; /* Session owner resets radio/controller. */
}

static SdioError link_data_width(void *ctx) {
  Probe *probe = ctx;
  SdioResult *probe_result = probe->result;
  if (probe_result->data_width_attempted) {
    return SDIO_BAD_ARGUMENT;
  }
  probe_result->data_width_attempted = true;
  stage(probe, SDIO_STAGE_DATA_WIDTH);
  SdioError error = check(probe);
  if (error) {
    goto failed;
  }
  if (!probe_result->data_clock_verified || probe_result->vendor != 0x271 ||
      probe_result->device != 0x201 || probe_result->chip_id != 0x0d000001) {
    error = SDIO_WIDTH_UNSUPPORTED;
    goto failed;
  }
  uint8_t bus;
  uint8_t caps;
  uint8_t irq;
  uint8_t value;
  error = direct(probe, false, 0, 7, &bus);
  if (error) {
    goto failed;
  }
  error = direct(probe, false, 0, 8, &caps);
  if (error) {
    goto failed;
  }
  error = direct(probe, false, 0, 4, &irq);
  if (error) {
    goto failed;
  }
  probe_result->width_bus_before = bus;
  probe_result->width_caps_before = caps;
  // Calico sdio.c: normal-speed cards support four-bit; low-speed requires
  // 4BLS. This profile remains normal-speed only. Polling keeps IRQs off.
  if ((caps & 0x40) || (bus & 3) != 0 || irq) {
    error = SDIO_WIDTH_UNSUPPORTED;
    goto failed;
  }
  // E4MI bit5 enables unsupported four-bit block-gap interrupts. Preserve
  // all other CCCR capabilities and interface bits, including card pull-up.
  value = (uint8_t)(caps & ~0x20u);
  if (value != caps) {
    error = direct(probe, true, 0, 8, &value);
    if (error) {
      goto failed;
    }
  }
  error = direct(probe, false, 0, 8, &probe_result->width_caps_after);
  if (error) {
    goto failed;
  }
  if (probe_result->width_caps_after != value) {
    error = SDIO_WIDTH_VERIFY;
    goto failed;
  }
  value = (uint8_t)((bus & ~3u) | 2u);
  error = direct(probe, true, 0, 7, &value);
  if (error) {
    goto failed;
  }
  // CMD52 uses the command line, independent of DAT bus width. No CMD53
  // is allowed between the card write and successful host-width change.
  error = direct(probe, false, 0, 7, &probe_result->width_bus_after);
  if (error) {
    goto failed;
  }
  if (probe_result->width_bus_after != value) {
    error = SDIO_WIDTH_VERIFY;
    goto failed;
  }
  error = wait_status(
      probe, now(probe), SDIO_STAT_BUSY, false, SDIO_BUSY_TIMEOUT, true);
  if (error) {
    goto failed;
  }
  uint16_t option = read_register16(probe, SDIO_REG_OPTION);
  if (!(option & SDIO_OPTION_WIDTH1)) {
    error = SDIO_WIDTH_VERIFY;
    goto failed;
  }
  write_register16(
      probe, SDIO_REG_OPTION, (uint16_t)(option & ~SDIO_OPTION_WIDTH1));
  probe_result->data_option = read_register16(probe, SDIO_REG_OPTION);
  if (probe_result->data_option != (uint16_t)(option & ~SDIO_OPTION_WIDTH1)) {
    error = SDIO_WIDTH_VERIFY;
    goto failed;
  }
  probe_result->data_bus_width = 4;
  probe_result->data_width_verified = true;
  stage(probe, SDIO_STAGE_DONE);
  return SDIO_OK;
failed:
  snapshot(probe);
  probe_result->error = error;
  return error; /* No retries/fallback with partial switch. */
}

static bool link_begin_service(void *ctx, uint32_t ms) {
  Probe *probe = ctx;
  if (ms > SDIO_SERVICE_MAX_MS || probe->serving ||
      probe->result->stage != SDIO_STAGE_DONE ||
      !probe->result->identity_valid || !probe->result->chip_id_valid ||
      check(probe) != SDIO_OK ||
      probe->io->ticks_per_ms > UINT32_MAX / (2u * SDIO_SERVICE_MAX_MS)) {
    return false;
  }
  probe->deadline_start = now(probe);
  probe->limit_ms = ms;
  probe->serving = true;
  return true;
}

SdioError sdio_probe(const SdioIo *host_io, SdioResult *probe_result) {
  return sdio_session(host_io, probe_result, NULL, NULL);
}

SdioError sdio_session(const SdioIo *host_io,
                       SdioResult *probe_result,
                       SdioContinuation run,
                       void *ctx) {
  if (!probe_result) {
    return SDIO_BAD_INTERFACE;
  }
  memset(probe_result, 0, sizeof(*probe_result));
  if (!host_io || !host_io->read16 || !host_io->read32 || !host_io->write16 ||
      !host_io->ticks || !host_io->service || !host_io->stage ||
      !host_io->reset || !host_io->select_atheros || !host_io->ticks_per_ms ||
      host_io->ticks_per_ms > UINT32_MAX / (2u * 60000u)) {
    return probe_result->error = SDIO_BAD_INTERFACE;
  }
  uint32_t start = host_io->ticks(host_io->ctx);
  Probe p = {host_io, probe_result, start, start, SDIO_PROBE_MS, false};
  probe_result->data_bus_width = 1;
  stage(&p, SDIO_STAGE_HOST);
  probe_result->controller_ports = read_register16(&p, SDIO_REG_PORT);
  probe_result->controller_revision = read_register16(&p, SDIO_REG_REVISION);
  if (probe_result->controller_ports == 0xffff ||
      !(probe_result->controller_ports & 0x700u)) {
    return probe_result->error = SDIO_NO_CONTROLLER;
  }
  stage(&p, SDIO_STAGE_RESET);
  host_io->reset(host_io->ctx, true);
  host_io->select_atheros(host_io->ctx);
  write_register32(&p, SDIO_REG_MASK, UINT32_MAX);
  write_register16(&p, SDIO_REG_SDIO_MODE, 0);
  write_register16(&p, SDIO_REG_SDIO_MASK, UINT16_MAX);
  write_register16(&p, SDIO_REG_EXT_SDIO, 0x700);
  write_register16(&p, SDIO_REG_CLOCK, 0);
  probe_result->error = delay(&p, 100);
  if (probe_result->error) {
    goto stop;
  }
  // Reset ONLY physical TMIO2. No call to the donor's all-controller init.
  write_register16(&p, SDIO_REG_RESET, 0);
  write_register16(&p, SDIO_REG_RESET, 1);
  write_register16(&p, SDIO_REG_FIFO32, 0);
  write_register16(&p, SDIO_REG_DMA, 0);
  write_register16(&p, SDIO_REG_LENGTH32, 0);
  write_register16(&p, SDIO_REG_BLOCKS32, 0);
  write_register16(&p, SDIO_REG_PORT, 0);
  write_register16(&p, SDIO_REG_STOP, 0);
  write_register16(
      &p,
      SDIO_REG_OPTION,
      0xc0e9); /* 1-bit, no-C2; timeout field 14, detect field 9. */
  write_register16(&p, SDIO_REG_EXT_MASK, UINT16_MAX);
  write_register16(&p, SDIO_REG_EXT_DAT3_MASK, UINT16_MAX);
  write_register32(&p, SDIO_REG_STATUS, SDIO_STAT_BUSY);
  host_io->reset(host_io->ctx, false);
  probe_result->error = delay(&p, 50);
  if (probe_result->error) {
    goto stop;
  }
  write_register16(&p, SDIO_REG_CLOCK, SDIO_CLOCK_DIV256);
  write_register16(&p, SDIO_REG_CLOCK, SDIO_CLOCK_DIV256 | SDIO_CLOCK_ENABLE);
  probe_result->error = delay(&p, 1);
  if (probe_result->error) {
    goto stop;
  }
  probe_result->error = identify(&p);
  if (!probe_result->error && run) {
    stage(&p, SDIO_STAGE_DONE);
    p.limit_ms = 60000;
    const SdioLink link = {&p,
                           link_transfer,
                           link_direct,
                           link_ticks,
                           link_cancel,
                           host_io->ticks_per_ms,
                           link_begin_service,
                           link_data_clock,
                           link_data_width};
    run(&link, probe_result, ctx);
  }
stop:
  // One attempt per call. Higher-level recovery may re-enter only
  // after this full quiesce. Stop without CMD12, speculative
  // target reset commands, pending interrupts, or touching the SD controller.
  host_io->reset(host_io->ctx, true);
  write_register16(&p, SDIO_REG_CLOCK, 0);
  write_register32(&p, SDIO_REG_MASK, UINT32_MAX);
  write_register16(&p, SDIO_REG_SDIO_MASK, UINT16_MAX);
  write_register16(&p, SDIO_REG_RESET, 0);
  write_register16(&p, SDIO_REG_RESET, 1);
  probe_result->quiesced = true;
  probe_result->elapsed_ticks = now(&p) - p.start;
  if (!probe_result->error && !run) {
    stage(&p, SDIO_STAGE_DONE);
  }
  return probe_result->error;
}

const char *sdio_error_name(SdioError error) {
  static const char *const names[] = {"OK",
                                      "BAD_INTERFACE",
                                      "UNSUPPORTED_MODEL",
                                      "NO_CONTROLLER",
                                      "CANCELLED",
                                      "PROBE_TIMEOUT",
                                      "BUSY_TIMEOUT",
                                      "RESPONSE_TIMEOUT",
                                      "CONTROLLER_ERROR",
                                      "CARD_ERROR",
                                      "OCR_TIMEOUT",
                                      "BAD_OCR",
                                      "BAD_RCA",
                                      "NOT_RESET",
                                      "CIS_RANGE",
                                      "CIS_FORMAT",
                                      "CIS_LIMIT",
                                      "NO_MANFID",
                                      "UNSUPPORTED_CARD",
                                      "FUNCTION_TIMEOUT",
                                      "FIFO_TIMEOUT",
                                      "DATA_TIMEOUT",
                                      "BAD_CHIP_ID",
                                      "BAD_ARGUMENT",
                                      "CLOCK_UNSUPPORTED",
                                      "CLOCK_VERIFY",
                                      "WIDTH_UNSUPPORTED",
                                      "WIDTH_VERIFY"};
  return (unsigned)error < sizeof(names) / sizeof(names[0]) ? names[error]
                                                            : "UNKNOWN_ERROR";
}

const char *sdio_stage_name(SdioStage s) {
  static const char *const names[] = {"RADIO HOST",
                                      "RADIO RESET",
                                      "SDIO CMD0",
                                      "SDIO OCR",
                                      "SDIO RCA",
                                      "SDIO SELECT",
                                      "SDIO CCCR",
                                      "SDIO CIS",
                                      "SDIO FBR",
                                      "SDIO FUNCTION",
                                      "RADIO CHIP ID",
                                      "RADIO ID OK",
                                      "SDIO DATA CLOCK",
                                      "SDIO 4-BIT"};
  return (unsigned)s < sizeof(names) / sizeof(names[0]) ? names[s]
                                                        : "UNKNOWN_STAGE";
}
