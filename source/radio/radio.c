/* SPDX-License-Identifier: GPL-3.0-only */
#include "radio.h"
#include <string.h>

// BMI/HTC/SDIO protocol facts: pinned Calico and Android3DS sources in
// docs/RADIO.md. Never use this as a general target memory interface.
// Native NWM implicit best-effort tuple. A reconnect retains this stream until
// the target reports timeout; see docs/RADIO.md for the native bitmap guard.
static const uint8_t best_effort_stream_body[63] = {
    [8] = 0x88, [9] = 0x13, [61] = 0xff};

static uint16_t u16(const uint8_t *p) {
  return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}

static uint32_t u32(const uint8_t *p) {
  return u16(p) | (uint32_t)u16(p + 2) << 16;
}

static void put16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v) {
  put16(p, (uint16_t)v);
  put16(p + 2, (uint16_t)(v >> 16));
}

static uint32_t ticks(RadioTransport *transport) {
  uint32_t value = transport->link->ticks(transport->link->ctx);
  radio_trace_clock(transport, value);
  return value;
}

static bool expired(RadioTransport *transport, uint32_t start, uint32_t ms) {
  return (uint32_t)(ticks(transport) - start) >=
         ms * transport->link->ticks_per_ms;
}

static RadioError service(RadioTransport *transport) {
  if ((!transport->service_active || transport->service_ms) &&
      expired(transport,
              transport->service_active ? transport->service_start
                                        : transport->started,
              transport->service_active ? transport->service_ms
                                        : RADIO_SESSION_MS)) {
    return RADIO_SESSION_TIMEOUT;
  }
  return transport->link->cancel(transport->link->ctx) ? RADIO_CANCELLED
                                                       : RADIO_OK;
}

static void stage(RadioTransport *transport, RadioStage s) {
  transport->result.stage = s;
  transport->result.stage_ticks[s] = ticks(transport) - transport->started;
  if (transport->stage_changed) {
    transport->stage_changed(s);
  }
}

#define TRY(expr)           \
  do {                      \
    RadioError e_ = (expr); \
    if (e_)                 \
      return e_;            \
  } while (0)
static RadioError transfer(RadioTransport *transport,
                           bool write,
                           uint32_t addr,
                           uint8_t *buf,
                           size_t n) {
  TRY(service(transport));
  SdioError e =
      transport->link->transfer(transport->link->ctx, write, addr, buf, n);
  if (e != SDIO_OK && e != SDIO_CANCELLED) {
    radio_trace_record(transport, RADIO_TRACE_IO_FAILURE, write, n, 0, e, addr);
  }
  return e == SDIO_OK ? RADIO_OK
                      : (e == SDIO_CANCELLED ? RADIO_CANCELLED : RADIO_IO);
}

static RadioError diag(RadioTransport *transport,
                       bool write,
                       uint32_t addr,
                       uint32_t *value) {
  uint8_t address[4], data[4];
  put32(address, addr);
  if (write) {
    put32(data, *value);
    TRY(transfer(transport, true, 0x474, data, 4));
  }
  uint32_t reg = write ? 0x478 : 0x47c;
  TRY(transfer(transport, true, reg + 1, address + 1, 3));
  TRY(transfer(
      transport, true, reg, address, 1)); /* Low byte triggers one operation. */
  if (!write) {
    TRY(transfer(transport, false, 0x474, data, 4));
    *value = u32(data);
  }
  return RADIO_OK;
}

static bool ram_range(const RadioProfile *profile,
                      uint32_t address,
                      size_t size) {
  return address >= profile->ram_start && address <= profile->ram_end &&
         size <= profile->ram_end - address;
}

static RadioError bmi_send(RadioTransport *transport, size_t size) {
  uint8_t count[4];
  uint32_t start = ticks(transport);
  if (size < 4 || size > 256 || size % 4) {
    return RADIO_ARGUMENT;
  }
  transport->result.bmi_last_command = u32(transport->tx);
  for (;;) {
    TRY(transfer(transport,
                 false,
                 0x450,
                 count,
                 4)); /* Low-byte read decrements ONCE. */
    if (count[0]) {
      break;
    }
    if (expired(transport, start, 1000)) {
      return RADIO_BMI_CREDIT_TIMEOUT;
    }
  }
  TRY(transfer(transport, true, 0x1000u - (uint32_t)size, transport->tx, size));
  ++transport->result.bmi_commands;
  return RADIO_OK;
}

static RadioError bmi_receive(RadioTransport *transport,
                              uint8_t *p,
                              size_t size,
                              uint32_t timeout) {
  uint8_t valid[4];
  uint32_t start = ticks(transport);
  if (size < 4 || size > 128 || size % 4) {
    return RADIO_ARGUMENT;
  }
  for (;;) {
    TRY(transfer(transport, false, 0x405, valid, 4));
    if (valid[0] & 1u) {
      break;
    }
    if (expired(transport, start, timeout)) {
      return RADIO_BMI_RESPONSE_TIMEOUT;
    }
  }
  return transfer(transport, false, 0x1000u - (uint32_t)size, p, size);
}

static RadioError bmi_target(RadioTransport *transport) {
  put32(transport->tx, 8);
  TRY(bmi_send(transport, 4));
  TRY(bmi_receive(transport, transport->rx, 4, 1000));
  transport->result.bmi_version = u32(transport->rx);
  if (transport->result.bmi_version != UINT32_MAX) {
    return RADIO_UNSUPPORTED;
  }
  TRY(bmi_receive(transport, transport->rx, 4, 1000));
  if (u32(transport->rx) != 12) {
    return RADIO_BMI_FORMAT;
  }
  TRY(bmi_receive(transport, transport->rx, 8, 1000));
  transport->result.bmi_version = u32(transport->rx);
  transport->result.bmi_type = u32(transport->rx + 4);
  return transport->result.bmi_version == transport->profile->bmi_version &&
                 transport->result.bmi_type == transport->profile->bmi_type
             ? RADIO_OK
             : RADIO_UNSUPPORTED;
}

static RadioError bmi_word(RadioTransport *transport,
                           uint32_t addr,
                           uint32_t value) {
  if (!ram_range(transport->profile, addr, 4) || addr % 4) {
    return RADIO_TARGET_RANGE;
  }
  put32(transport->tx, 3);
  put32(transport->tx + 4, addr);
  put32(transport->tx + 8, 4);
  put32(transport->tx + 12, value);
  return bmi_send(transport, 16);
}

static RadioError bmi_soc(RadioTransport *transport,
                          bool write,
                          uint32_t address,
                          uint32_t *value) {
  // Only the four documented volatile clock/sleep registers of this profile.
  if (address != 0x180c0 && address != 0x40c4 && address != 0x4028 &&
      address != 0x4020) {
    return RADIO_TARGET_RANGE;
  }
  put32(transport->tx, write ? 7 : 6);
  put32(transport->tx + 4, address);
  if (write) {
    put32(transport->tx + 8, *value);
  }
  TRY(bmi_send(transport, write ? 12 : 8));
  if (!write) {
    TRY(bmi_receive(transport, transport->rx, 4, 1000));
    *value = u32(transport->rx);
  }
  return RADIO_OK;
}

static RadioError bmi_blob(RadioTransport *transport,
                           const uint8_t *p,
                           size_t n,
                           uint32_t address,
                           bool lz) {
  if (!p || !n || n > 43000) {
    return RADIO_ARGUMENT;
  }
  size_t padded = (n + 3u) & ~3u;
  if (!ram_range(transport->profile, address, padded) || address % 4) {
    return RADIO_TARGET_RANGE;
  }
  if (lz) {
    put32(transport->tx, 13);
    put32(transport->tx + 4, address);
    TRY(bmi_send(transport, 8));
  }
  for (size_t at = 0; at < padded;) {
    // 244-byte chunks leave room for the largest (WRITE_MEMORY) header.
    size_t chunk = padded - at;
    if (chunk > 244) {
      chunk = 244;
    }
    size_t header = lz ? 8 : 12;
    memset(transport->tx, 0, header + chunk);
    put32(transport->tx, lz ? 14 : 3);
    if (lz) {
      put32(transport->tx + 4, (uint32_t)chunk);
    } else {
      put32(transport->tx + 4, address + (uint32_t)at);
      put32(transport->tx + 8, (uint32_t)chunk);
    }
    size_t original = chunk;
    if (original > n - at) {
      original = n - at;
    }
    memcpy(transport->tx + header, p + at, original);
    TRY(bmi_send(transport, header + chunk));
    transport->result.upload_bytes += (uint32_t)original;
    at += chunk;
  }
  if (lz) {
    put32(transport->tx, 13);
    put32(transport->tx + 4, 0);
    TRY(bmi_send(transport, 8));
  }
  return RADIO_OK;
}

static RadioError bootstrap(RadioTransport *transport,
                            const RadioFirmware *firmware) {
  const RadioProfile *profile = transport->profile;
  RadioResult *radio_result = &transport->result;
  uint32_t value;
  stage(transport, RADIO_COLD_STATE);
  TRY(diag(transport, false, profile->hi + 0x58, &radio_result->board_before));
  if (radio_result->board_before) {
    return RADIO_NOT_COLD; /* No speculative warm soft reset. */
  }
  stage(transport, RADIO_TARGET_INFO);
  TRY(bmi_target(transport));
  stage(transport, RADIO_CLOCKS);
  TRY(bmi_word(transport, profile->hi, 2));
  TRY(bmi_soc(transport, false, 0x180c0, &value));
  value |= 8;
  TRY(bmi_soc(transport, true, 0x180c0, &value));
  TRY(bmi_soc(transport, false, 0x40c4, &value));
  value |= 1;
  TRY(bmi_soc(transport, true, 0x40c4, &value));
  value = 5;
  TRY(bmi_soc(transport, true, 0x4028, &value));
  value = 0;
  TRY(bmi_soc(transport, true, 0x4020, &value));
  stage(transport, RADIO_HELPER_LOAD);
  TRY(bmi_blob(transport,
               firmware->data[3],
               firmware->size[3],
               profile->main_load,
               false));
  TRY(bmi_blob(transport,
               firmware->data[2],
               firmware->size[2],
               profile->helper_load,
               false));
  stage(transport, RADIO_HELPER_EXECUTE);
  put32(transport->tx, 4);
  put32(transport->tx + 4, profile->helper_execute);
  put32(transport->tx + 8, profile->helper_parameter);
  TRY(bmi_send(transport, 12));
  TRY(bmi_receive(transport, transport->rx, 4, 5000));
  radio_result->helper_result = u32(transport->rx);
  stage(transport, RADIO_MAIN_LOAD);
  TRY(bmi_blob(transport,
               firmware->data[1],
               firmware->size[1],
               profile->main_load,
               true));
  TRY(bmi_blob(transport,
               firmware->data[3],
               firmware->size[3],
               profile->main_load,
               false));
  stage(transport, RADIO_DATASET_LOAD);
  TRY(bmi_blob(transport,
               firmware->data[0],
               firmware->size[0],
               profile->dataset_load,
               false));
  TRY(bmi_word(transport, profile->hi + 0x18, profile->dataset_load));
  TRY(bmi_word(transport, profile->hi + 0x6c, 128));
  TRY(bmi_word(transport, profile->hi + 0x74, 0x63));
  stage(transport, RADIO_BMI_HANDOFF);
  put32(transport->tx, 1);
  TRY(bmi_send(transport, 4));
  stage(transport, RADIO_BOARD_READY);
  uint32_t start = ticks(transport);
  for (;;) {
    TRY(diag(transport, false, profile->hi + 0x58, &radio_result->board_after));
    if (radio_result->board_after == 1) {
      break;
    }
    if (radio_result->board_after) {
      return RADIO_BOARD_INVALID;
    }
    if (expired(transport, start, 3000)) {
      return RADIO_BOARD_TIMEOUT;
    }
  }
  TRY(diag(transport, false, profile->hi + 0x54, &radio_result->board_pointer));
  if (!ram_range(profile, radio_result->board_pointer, 0x300) ||
      radio_result->board_pointer % 4) {
    return RADIO_BOARD_INVALID;
  }
  // Read only the board version/type word: no calibration/MAC dump. The
  // native helper/ROM reads real EEPROM; this host never supplies board data.
  TRY(diag(transport, false, radio_result->board_pointer + 0x10, &value));
  if ((value >> 24) != 0x60) {
    return RADIO_BOARD_INVALID;
  }
  return RADIO_OK;
}

static RadioError mailbox(RadioTransport *transport,
                          bool write,
                          uint8_t *p,
                          size_t bytes) {
  size_t padded = (bytes + 127u) & ~127u;
  if (!bytes || padded > RADIO_PACKET_MAX) {
    return RADIO_HTC_FORMAT;
  }
  if (write) {
    memset(p + bytes, 0, padded - bytes);
  }
#if FIRMFTP_RADIO_TRACE
  if (!transport->trace.frozen) {
    transport->trace.mailbox_bytes = (uint16_t)bytes;
    transport->trace.mailbox_padded = (uint16_t)padded;
    transport->trace.mailbox_completed = 0;
  }
#endif
  for (size_t at = 0; at < padded;) {
    size_t n = padded - at;
    if (n > 512) {
      n = 512;
    }
    TRY(transfer(transport,
                 write,
                 0x1000u - (uint32_t)padded + (uint32_t)at,
                 p + at,
                 n));
    at += n;
#if FIRMFTP_RADIO_TRACE
    if (!transport->trace.frozen) {
      transport->trace.mailbox_completed = (uint16_t)at;
    }
#endif
  }
  if (write) {
    ++transport->result.tx_packets;
  } else {
    ++transport->result.rx_packets;
  }
  return RADIO_OK;
}

static RadioError receive_frame(RadioTransport *transport,
                                uint32_t timeout,
                                uint8_t *ep,
                                const uint8_t **p,
                                size_t *n) {
  uint32_t look = transport->lookahead, start = ticks(transport);
  radio_trace_rx(transport, look, look != 0);
  transport->lookahead = 0;
  RadioHtcDiagnostic *h = &transport->result.htc;
  memset(h, 0, sizeof(*h));
  h->check = RADIO_HTC_CHECK_LOOKAHEAD;
  while (!look) {
    uint8_t regs[16];
    TRY(transfer(transport, false, 0x400, regs, sizeof(regs)));
    radio_trace_status(transport, regs);
    RadioResult *radio_result = &transport->result;
    radio_result->host_status = regs[0];
    radio_result->cpu_status = regs[1];
    radio_result->error_status = regs[2];
    radio_result->count_status = regs[3];
    radio_result->lookahead_valid = regs[5];
    // Fail safely on target assertion or FIFO error. Never dump crash RAM.
    if (regs[1] || regs[2] || (regs[3] & 1u)) {
      return RADIO_TARGET_ERROR;
    }
    if (regs[5] & 1u) {
      look = u32(regs + 8);
      if (!look) {
        return RADIO_HTC_FORMAT;
      }
    }
    if (!look && expired(transport, start, timeout)) {
      return RADIO_HTC_TIMEOUT;
    }
  }
  h->lookahead = look;
#if FIRMFTP_RADIO_TRACE
  if (!transport->trace.frozen) {
    transport->trace.rx_lookahead = look;
  }
#endif
  size_t size = 6u + (look >> 16);
  if (size > RADIO_PACKET_MAX || (look & 255u) >= RADIO_ENDPOINTS) {
    return RADIO_HTC_FORMAT;
  }
  TRY(mailbox(transport, false, transport->rx, size));
  h->header = u32(transport->rx);
  h->header_valid = true;
  h->control[0] = transport->rx[4];
  h->control[1] = transport->rx[5];
  h->check = RADIO_HTC_CHECK_LOOKAHEAD_MATCH;
  if (u32(transport->rx) != look) {
    return RADIO_HTC_FORMAT;
  }
  return radio_decode_htc(transport, transport->rx, size, ep, p, n);
}

static RadioError receive(RadioTransport *transport,
                          uint32_t timeout,
                          uint8_t *ep,
                          const uint8_t **p,
                          size_t *n) {
  RadioError error = receive_frame(transport, timeout, ep, p, n);
  radio_trace_failure(transport, error);
  if (!error && *ep && *ep == transport->result.control_endpoint) {
    radio_trace_event(transport, *p, *n);
    // Observe every control RX, including events consumed while draining a
    // rescan or waiting for credits. Malformed notifications cannot invalidate
    // stream state. Preserve the existing unknown-event handling policy.
    if (*n == 6 && u16(*p) == 0x1007 && (*p)[5] == 0) {
      transport->best_effort_stream = false;
    }
  } else if (!error && *ep) {
    radio_trace_data_rx(transport, *ep, *p, *n);
  }
  return error;
}

static RadioError decode_observed(RadioTransport *transport,
                                  const uint8_t *p,
                                  size_t n) {
  // Late beacons/completion from the previous scan cannot satisfy this one.
  // Disconnect/key-delete responses are handled before a new scan is sent.
  if (transport->recovering && n >= 2 &&
      (u16(p) == 0x1004 || u16(p) == 0x100a) &&
      (transport->result.stage != RADIO_SCAN || transport->result.scan_done)) {
    return RADIO_OK;
  }
  RadioError e = radio_decode_wmi(transport, p, n);
  radio_trace_failure(transport, e);
  if (!e && !transport->event_ignored && transport->observe) {
    transport->observe(transport->observe_ctx, p, n);
  }
  return e;
}

static RadioError wait_frame(RadioTransport *transport,
                             uint8_t ep,
                             const uint8_t *p,
                             size_t n) {
  if (ep == transport->result.control_endpoint) {
    return decode_observed(transport, p, n);
  }
  if (transport->recovering && ep && ep < RADIO_ENDPOINTS &&
      transport->result.endpoints[ep].service >= 0x101 &&
      transport->result.endpoints[ep].service <= 0x104) {
    ++transport->recovery_discarded;
    return RADIO_OK;
  }
  return RADIO_HTC_FORMAT;
}

static RadioError send(RadioTransport *transport,
                       uint8_t ep,
                       const uint8_t *p,
                       size_t n) {
  RadioResult *radio_result = &transport->result;
  if (n > RADIO_PACKET_MAX - 6 || ep >= RADIO_ENDPOINTS) {
    return RADIO_ARGUMENT;
  }
  unsigned credits = 0;
  if (ep) {
    if (!radio_result->endpoints[ep].service ||
        n > radio_result->endpoints[ep].max_message ||
        !radio_result->credit_size) {
      return RADIO_HTC_SERVICE;
    }
    credits = (unsigned)(n + 6 + radio_result->credit_size - 1) /
              radio_result->credit_size;
    uint32_t start = ticks(transport);
    while (radio_result->credit_available < credits) {
      if (expired(transport, start, 1000)) {
        return RADIO_HTC_CREDITS;
      }
      uint8_t from;
      const uint8_t *body;
      size_t length;
      RadioError e = receive(transport, 1000, &from, &body, &length);
      if (e) {
        return e == RADIO_HTC_TIMEOUT ? RADIO_HTC_CREDITS : e;
      }
      if (length) {
        TRY(wait_frame(transport, from, body, length));
      }
    }
  }
  // p may refer to tx+6, so prepare payload before clearing only the header.
  memmove(transport->tx + 6, p, n);
  memset(transport->tx, 0, 6);
  transport->tx[0] = ep;
  transport->tx[1] = ep ? 1 : 0;
  put16(transport->tx + 2, (uint16_t)n);
  radio_trace_tx(transport, false, ep, transport->tx + 6, n, RADIO_OK);
  RadioError error = mailbox(transport, true, transport->tx, n + 6);
  if (error) {
    radio_trace_tx(transport, true, ep, transport->tx + 6, n, error);
    radio_trace_failure(transport, error);
    return error;
  }
  if (ep) {
    radio_result->credit_available -= (uint16_t)credits;
    radio_result->endpoints[ep].debt += (uint16_t)credits;
  }
  radio_trace_tx(transport, true, ep, transport->tx + 6, n, RADIO_OK);
  return RADIO_OK;
}

// CMD52 has the same cancellation contract as CMD53. Preserve cancellation
// during FBR setup instead of reporting a controller failure to recovery.
static RadioError direct_byte(RadioTransport *transport,
                              bool write,
                              uint32_t address,
                              uint8_t *value) {
  TRY(service(transport));
  SdioError error =
      transport->link->direct(transport->link->ctx, write, address, value);
  return error == SDIO_OK          ? RADIO_OK
         : error == SDIO_CANCELLED ? RADIO_CANCELLED
                                   : RADIO_IO;
}

static RadioError htc(RadioTransport *transport) {
  RadioResult *radio_result = &transport->result;
  uint8_t ep;
  const uint8_t *body;
  size_t n;
  // Only mailbox 0 is used. Byte-mode SDIO remains at the validated
  // identification clock. Set the card's function-1 block size to match HTC's
  // 128-byte padding.
  uint8_t v = 128;
  TRY(direct_byte(transport, true, 0x110, &v));
  v = 0;
  TRY(direct_byte(transport, true, 0x111, &v));
  TRY(direct_byte(transport, false, 0x110, &v));
  if (v != 128) {
    return RADIO_IO;
  }
  TRY(direct_byte(transport, false, 0x111, &v));
  if (v) {
    return RADIO_IO;
  }
  stage(transport, RADIO_HTC_READY);
  TRY(receive(transport, 3000, &ep, &body, &n));
  RadioHtcDiagnostic *h = &radio_result->htc;
  // Inspect only the documented READY fields, after framing and ID checks.
  // Even an unexpected length must remain diagnosable without a body dump.
  if (!ep && n >= 2) {
    h->control_id = u16(body);
    h->control_valid = true;
  }
  if (h->control_valid && h->control_id == 1 && n >= 8) {
    h->ready_credits = u16(body + 2);
    h->ready_credit_size = u16(body + 4);
    h->ready_endpoints = body[6];
    h->ready_valid = true;
  }
  h->check = RADIO_HTC_CHECK_READY_ENDPOINT;
  if (ep) {
    return RADIO_HTC_FORMAT;
  }
  h->check = RADIO_HTC_CHECK_READY_LENGTH;
  if (n != 8) {
    return RADIO_HTC_FORMAT;
  }
  h->check = RADIO_HTC_CHECK_READY_ID;
  if (u16(body) != 1) {
    return RADIO_HTC_FORMAT;
  }
  h->check = RADIO_HTC_CHECK_READY_CREDITS;
  if (!u16(body + 2) || u16(body + 2) > 255) {
    return RADIO_HTC_FORMAT;
  }
  h->check = RADIO_HTC_CHECK_READY_CREDIT_SIZE;
  if (!u16(body + 4) || u16(body + 4) > RADIO_PACKET_MAX) {
    return RADIO_HTC_FORMAT;
  }
  h->check = RADIO_HTC_CHECK_READY_ENDPOINTS;
  // READY advertises target capacity, not a required host table size.
  // M2-002 observed 22; we use only five services and bound each assignment
  // separately, like the pinned donor's HTCConnectService/ENDPOINT_MAX check.
  if (body[6] < 6) {
    return RADIO_HTC_FORMAT;
  }
  h->check = RADIO_HTC_CHECK_NONE;
  radio_result->credit_total = radio_result->credit_available = u16(body + 2);
  radio_result->credit_size = u16(body + 4);
  radio_result->max_endpoints = body[6];
  radio_result->htc_ready = true;
  stage(transport, RADIO_HTC_CONNECT);
  for (uint16_t id = 0x100; id <= 0x104; ++id) {
    uint8_t cmd[8] = {2, 0};
    put16(cmd + 2, id);
    put16(cmd + 4, id == 0x100 ? 0 : 5);
    TRY(send(transport, 0, cmd, sizeof(cmd)));
    TRY(receive(transport, 1000, &ep, &body, &n));
    h->check = RADIO_HTC_CHECK_SERVICE;
    if (!ep && n >= 2) {
      h->control_id = u16(body);
      h->control_valid = true;
    }
    if (!ep && n >= 10 && u16(body) == 3) {
      h->service_id = u16(body + 2);
      h->service_status = body[4];
      h->service_endpoint = body[5];
      h->service_max_message = u16(body + 6);
      h->service_valid = true;
    }
    if (ep || n < 10 || u16(body) != 3 || u16(body + 2) != id ||
        n != 10u + body[8]) {
      return RADIO_HTC_FORMAT;
    }
    uint8_t assigned = body[5];
    uint16_t max = u16(body + 6);
    if (body[4] || !assigned || assigned >= RADIO_ENDPOINTS ||
        assigned >= radio_result->max_endpoints || !max ||
        max > RADIO_PACKET_MAX - 6 ||
        radio_result->endpoints[assigned].service) {
      return RADIO_HTC_SERVICE;
    }
    radio_result->endpoints[assigned] = (RadioEndpoint){id, max, 0};
    if (id == 0x100) {
      radio_result->control_endpoint = assigned;
    }
    h->check = RADIO_HTC_CHECK_NONE;
  }
  stage(transport, RADIO_HTC_SETUP);
  const uint8_t done[2] = {4, 0};
  return send(transport, 0, done, 2);
}

static RadioError wmi_send(RadioTransport *transport,
                           uint16_t command,
                           const uint8_t *p,
                           size_t n) {
  if (n > 128) {
    return RADIO_ARGUMENT;
  }
  uint8_t message[130];
  put16(message, command);
  if (n) {
    memcpy(message + 2, p, n);
  }
  RadioError error =
      send(transport, transport->result.control_endpoint, message, n + 2);
  // Operational key commands may carry private material. PIO has completed
  // on return; no queued/DMA user owns either copy. Do not retain stack or
  // mailbox copies, including when the transport fails.
  volatile uint8_t *wipe = message;
  for (size_t i = 0; i < sizeof(message); ++i) {
    wipe[i] = 0;
  }
  wipe = transport->tx;
  for (size_t i = 0; i < sizeof(transport->tx); ++i) {
    wipe[i] = 0;
  }
  return error;
}

static RadioError wmi_wait(RadioTransport *transport,
                           const bool *done,
                           uint32_t timeout,
                           RadioError timed_out) {
  uint32_t start = ticks(transport);
  while (!*done) {
    if (expired(transport, start, timeout)) {
      return timed_out;
    }
    uint8_t ep;
    const uint8_t *p;
    size_t n;
    // 100 ms slices preserve overall deadline even during credit-only RX.
    RadioError e = receive(transport, 100, &ep, &p, &n);
    if (e == RADIO_HTC_TIMEOUT) {
      continue;
    }
    if (e) {
      return e;
    }
    if (n) {
      TRY(wait_frame(transport, ep, p, n));
    }
  }
  return RADIO_OK;
}

static bool scan_plan_valid(const RadioScanPlan *plan) {
  if (!plan) {
    return true;
  }
  if (plan->count > RADIO_SCAN_NETWORK_MAX) {
    return false;
  }
  for (unsigned i = 0; i < plan->count; ++i) {
    if (!plan->networks[i] || !plan->networks[i]->ssid_length ||
        plan->networks[i]->ssid_length > 32) {
      return false;
    }
  }
  return true;
}

// Disable unused entries too: association used slot 0, and a previous batch
// or configuration may have armed more discovery slots than the current one.
static RadioError probe_slots(RadioTransport *transport,
                              const WifiConfig *const *profiles,
                              unsigned count) {
  for (unsigned slot = 0; slot <= RADIO_SCAN_PROBE_SLOTS; ++slot) {
    uint8_t probe[35] = {0};
    probe[0] = (uint8_t)slot;
    if (slot && slot <= count) {
      const WifiConfig *profile = profiles[slot - 1];
      probe[1] = 1;  // SPECIFIC_SSID, never a wildcard probe.
      probe[2] = profile->ssid_length;
      memcpy(probe + 3, profile->ssid, profile->ssid_length);
    }
    TRY(wmi_send(transport, 0x0a, probe, sizeof(probe)));
  }
  return RADIO_OK;
}

static RadioError scan_pass(RadioTransport *transport, bool active) {
  RadioResult *radio_result = &transport->result;
  uint8_t params[20] = {0};
  put16(params, 0xffff);
  put16(params + 2, 0xffff);
  put16(params + 4, 0xffff);
  put16(params + 8, 200);
  params[10] = 3;
  params[11] = active ? 0x14 : 0x10;  // REPORT_BSSINFO plus optional ACTIVE.
  // Native NWM offset 14 is probes-per-SSID, not padding. Zero active dwell
  // fields retain firmware defaults; passive dwell remains bounded at 200 ms.
  if (active) {
    put16(params + 14, 3);
  }
  TRY(wmi_send(transport, 8, params, sizeof(params)));
  uint8_t filter[8] = {1, 0, 0, 0, 0, 0, 0, 0};
  TRY(wmi_send(transport, 9, filter, sizeof(filter)));
  uint8_t start[18 + 2 * RADIO_CHANNELS] = {0};
  put32(start, 1);
  start[17] = radio_result->channel_count;
  for (unsigned i = 0; i < radio_result->channel_count; ++i) {
    put16(start + 18 + 2 * i, radio_result->channels[i]);
  }
  radio_result->scan_done = false;
  radio_result->scan_status = 0;
  stage(transport, RADIO_SCAN);
  TRY(wmi_send(transport, 7, start, 18u + 2u * radio_result->channel_count));
  TRY(wmi_wait(transport, &radio_result->scan_done, 12000, RADIO_SCAN_TIMEOUT));
  stage(transport, RADIO_SCAN_COMPLETE);
  return RADIO_OK;
}

// Drain late scan/data events while retaining credit reports. Application
// owners are already stopped; no old packet is passed to a new association.
static RadioError drain_scan_events(RadioTransport *transport) {
  uint32_t start = ticks(transport);
  radio_trace_record(transport,
                     RADIO_TRACE_DRAIN_BEGIN,
                     0,
                     0,
                     0,
                     0,
                     transport->recovery_discarded);
  for (;;) {
    if (expired(transport, start, 1000)) {
      return RADIO_HTC_TIMEOUT;
    }
    uint8_t endpoint;
    const uint8_t *packet;
    size_t size;
    RadioError error = receive(transport, 1, &endpoint, &packet, &size);
    if (error == RADIO_HTC_TIMEOUT) {
      radio_trace_record(transport,
                         RADIO_TRACE_DRAIN_END,
                         0,
                         0,
                         0,
                         error,
                         transport->recovery_discarded);
      return RADIO_OK;
    }
    if (error) {
      return error;
    }
    if (size) {
      TRY(wait_frame(transport, endpoint, packet, size));
    }
  }
}

static RadioError discovery_scan(RadioTransport *transport) {
  const RadioScanPlan *plan = transport->scan_plan;
  const WifiConfig *unique[RADIO_SCAN_NETWORK_MAX];
  unsigned count = 0;
  for (unsigned i = 0; plan && i < plan->count; ++i) {
    const WifiConfig *profile = plan->networks[i];
    unsigned earlier = 0;
    while (
        earlier < count &&
        (unique[earlier]->ssid_length != profile->ssid_length ||
         memcmp(unique[earlier]->ssid, profile->ssid, profile->ssid_length))) {
      ++earlier;
    }
    if (earlier == count) {
      unique[count++] = profile;
    }
  }
  if (!count) {
    TRY(scan_pass(transport, false));
  } else {
    // Only scan windows accept BSS/completion events. Between passes, delayed
    // events are drained without satisfying the next pass's completion flag.
    transport->recovering = true;
    for (unsigned first = 0; first < count; first += RADIO_SCAN_PROBE_SLOTS) {
      unsigned batch = count - first;
      if (batch > RADIO_SCAN_PROBE_SLOTS) {
        batch = RADIO_SCAN_PROBE_SLOTS;
      }
      TRY(probe_slots(transport, unique + first, batch));
      TRY(drain_scan_events(transport));
      TRY(scan_pass(transport, true));
    }
    // On success/absence, no directed probe survives into association. On an
    // error the caller must quiesce/reset the radio, never reuse partial setup.
    TRY(probe_slots(transport, NULL, 0));
    TRY(drain_scan_events(transport));
  }
  RadioResult *radio_result = &transport->result;
  if (!radio_result->ap_count) {
    return RADIO_NO_NETWORKS;
  }
  if (!transport->config->ssid_length) {
    return RADIO_AP_UNCONFIGURED;
  }
  return radio_result->target_count ? RADIO_OK : RADIO_AP_NOT_FOUND;
}

static RadioError scan(RadioTransport *transport) {
  RadioResult *radio_result = &transport->result;
  const RadioProfile *profile = transport->profile;
  stage(transport, RADIO_WMI_READY);
  TRY(wmi_wait(transport, &radio_result->wmi_ready, 3000, RADIO_WMI_TIMEOUT));
  uint32_t app;
  TRY(diag(transport, false, profile->hi, &app));
  // Xtensa cached RAM alias -> physical RAM. Accept exactly either mapping.
  if (app >= 0x900000 && app < 0xa00000) {
    app -= 0x400000;
  }
  if (app % 4 || !ram_range(profile, app, 4) || app < profile->hi + 0x100 ||
      (app >= radio_result->board_pointer &&
       app < radio_result->board_pointer + 0x300)) {
    return RADIO_TARGET_RANGE;
  }
  uint32_t protocol = 2;
  TRY(diag(transport, true, app, &protocol));
  uint8_t zero[4] = {0};
  TRY(wmi_send(transport, 0x47, zero, 4)); /* Type4 heartbeat timeout off. */
  stage(transport, RADIO_CHANNEL_QUERY);
  TRY(wmi_send(transport, 0x0e, NULL, 0));
  TRY(wmi_wait(
      transport, &radio_result->channels_ready, 2000, RADIO_WMI_TIMEOUT));
  // Firmware-owned allowed-channel list only; no regulatory or TX-power
  // overrides. Directed probes use only SSIDs supplied by the application.
  return discovery_scan(transport);
}

static RadioError rescan(RadioTransport *transport) {
  // Pinned WMI_DISCONNECT_CMDID=3, DELETE_CIPHER_KEY_CMDID=0x17,
  // WMI_DELETE_CIPHER_KEY_CMD={u8 keyIndex}, maximum index3. No persistent
  // device writes. FIFO control ordering puts all deletes before scanning.
  // Source/protocol provenance and hardware uncertainty: REFERENCES.md.
  TRY(wmi_send(transport, 3, NULL, 0));
  for (uint8_t key = 0; key < 4; ++key) {
    TRY(wmi_send(transport, 0x17, &key, 1));
  }
  // Association narrowed the channel mask. Restore only firmware-provided
  // permitted channels, using the existing 2.4 GHz PHY tuple.
  uint8_t channels[4 + 2 * RADIO_CHANNELS] = {0, 0, 2, 0};
  channels[3] = transport->result.channel_count;
  for (unsigned i = 0; i < transport->result.channel_count; ++i) {
    put16(channels + 4 + 2 * i, transport->result.channels[i]);
  }
  TRY(wmi_send(
      transport, 0x11, channels, 4u + 2u * transport->result.channel_count));
  TRY(drain_scan_events(transport));
  return discovery_scan(transport);
}

RadioError radio_rescan(RadioTransport *transport,
                        const WifiConfig *config,
                        void (*observe)(void *, const uint8_t *, size_t),
                        void *ctx,
                        const RadioScanPlan *scan_plan) {
  if (!transport || !transport->link || !config || config->ssid_length > 32 ||
      !scan_plan_valid(scan_plan) || !transport->service_active ||
      !transport->result.wmi_ready || !transport->result.channels_ready ||
      !transport->result.channel_count ||
      transport->result.channel_count > RADIO_CHANNELS ||
      (transport->result.error != RADIO_OK &&
       transport->result.error != RADIO_NO_NETWORKS &&
       transport->result.error != RADIO_AP_NOT_FOUND)) {
    return RADIO_ARGUMENT;
  }
  transport->config = config;
  transport->scan_plan = scan_plan;
  transport->observe = observe;
  transport->observe_ctx = ctx;
  transport->recovering = true;
  radio_trace_record(transport,
                     RADIO_TRACE_RESCAN_BEGIN,
                     0,
                     0,
                     0,
                     0,
                     transport->trace.observed_streams);
  transport->result.stage = RADIO_SCAN_COMPLETE;
  transport->result.scan_done = false;
  transport->result.scan_status = 0;
  transport->result.ap_count = transport->result.target_count = 0;
  transport->result.bss_events = transport->result.ap_overflow = 0;
  transport->result.rejected_bss = 0;
  memset(transport->result.aps, 0, sizeof(transport->result.aps));
  RadioError e = rescan(transport);
  radio_trace_failure(transport, e);
  radio_trace_record(transport,
                     RADIO_TRACE_RESCAN_END,
                     0,
                     0,
                     0,
                     e,
                     transport->recovery_discarded);
  transport->recovering = false;
  return transport->result.error = e;
}

RadioError radio_run(RadioTransport *transport,
                     const SdioLink *link,
                     const SdioResult *probe_result,
                     const RadioProfile *profile,
                     const RadioFirmware *firmware,
                     const WifiConfig *config,
                     void (*notify)(RadioStage)) {
  return radio_run_observed(transport,
                            link,
                            probe_result,
                            profile,
                            firmware,
                            config,
                            notify,
                            NULL,
                            NULL,
                            NULL);
}

RadioError radio_run_observed(RadioTransport *transport,
                              const SdioLink *link,
                              const SdioResult *probe_result,
                              const RadioProfile *profile,
                              const RadioFirmware *firmware,
                              const WifiConfig *config,
                              void (*notify)(RadioStage),
                              void (*observe)(void *, const uint8_t *, size_t),
                              void *ctx,
                              const RadioScanPlan *scan_plan) {
  if (!transport) {
    return RADIO_ARGUMENT;
  }
  memset(transport, 0, sizeof(*transport));
  if (!link || !link->transfer || !link->direct || !link->ticks ||
      !link->cancel || !link->ticks_per_ms ||
      link->ticks_per_ms > UINT32_MAX / (2u * RADIO_SESSION_MS) || !profile ||
      !probe_result || !config || config->ssid_length > 32 ||
      !scan_plan_valid(scan_plan)) {
    return transport->result.error = RADIO_ARGUMENT;
  }
  transport->link = link;
  transport->profile = profile;
  transport->config = config;
  transport->scan_plan = scan_plan;
  transport->stage_changed = notify;
  transport->started = ticks(transport);
  radio_trace_record(transport, RADIO_TRACE_BOOT, 0, 0, 0, 0, 0);
  transport->observe = observe;
  transport->observe_ctx = ctx;
  stage(transport, RADIO_VALIDATE);
  RadioError e =
      radio_verify_firmware(profile,
                            firmware,
                            &transport->result.verified_blobs,
                            &transport->result.firmware_mismatch_mask);
  if (!e && (!probe_result->identity_valid || !probe_result->chip_id_valid ||
             probe_result->vendor != profile->vendor ||
             probe_result->device != profile->device ||
             probe_result->chip_id != profile->chip_id)) {
    e = RADIO_UNSUPPORTED;
  }
  if (!e && (profile->dataset_load <= profile->main_load ||
             !radio_lz_size(firmware->data[1],
                            firmware->size[1],
                            profile->dataset_load - profile->main_load,
                            &transport->result.expanded_bytes))) {
    e = RADIO_FIRMWARE_FORMAT;
  }
  if (!e) {
    e = bootstrap(transport, firmware);
  }
  if (!e) {
    e = htc(transport);
  }
  if (!e) {
    e = scan(transport);
  }
  transport->recovering = false;
  transport->result.elapsed_ticks = ticks(transport) - transport->started;
  return transport->result.error =
             e; /* Caller always resets/quiesces through SDIO. */
}

RadioError radio_control_try(RadioTransport *transport,
                             uint16_t command,
                             const uint8_t *p,
                             size_t n) {
  if (!transport || !transport->link || n > 128 || (n && !p) ||
      !transport->result.wmi_ready || !transport->result.credit_size) {
    return RADIO_ARGUMENT;
  }
  bool implicit_best_effort = command == 5 &&
                              n == sizeof(best_effort_stream_body) &&
                              !memcmp(p, best_effort_stream_body, n);
  if (implicit_best_effort && transport->best_effort_stream) {
    return service(transport);
  }
  unsigned needed = (unsigned)(n + 8 + transport->result.credit_size - 1) /
                    transport->result.credit_size;
  if (transport->result.credit_available < needed) {
    return RADIO_HTC_CREDITS;
  }
  RadioError error = wmi_send(transport, command, p, n);
  if (error == RADIO_OK && implicit_best_effort) {
    transport->best_effort_stream = true;
  }
  return error;
}

bool radio_begin_service(RadioTransport *transport, uint32_t ms) {
  if (!transport || !transport->link || !transport->link->begin_service ||
      ms > SDIO_SERVICE_MAX_MS ||
      transport->link->ticks_per_ms > UINT32_MAX / (2u * SDIO_SERVICE_MAX_MS) ||
      transport->service_active ||
      (transport->result.error != RADIO_OK &&
       transport->result.error != RADIO_NO_NETWORKS &&
       transport->result.error != RADIO_AP_NOT_FOUND) ||
      transport->result.stage != RADIO_SCAN_COMPLETE ||
      !transport->result.scan_done || !transport->result.wmi_ready ||
      !transport->result.channels_ready || !transport->result.channel_count ||
      service(transport) != RADIO_OK) {
    return false;
  }
  if (!transport->link->begin_service(transport->link->ctx, ms)) {
    return false;
  }
  transport->service_start = ticks(transport);
  transport->service_ms = ms;
  transport->service_active = true;
  return true;
}

RadioError radio_receive(RadioTransport *transport,
                         uint32_t timeout,
                         uint8_t *ep,
                         const uint8_t **p,
                         size_t *n) {
  if (!transport || !transport->link || !ep || !p || !n || !timeout ||
      timeout > 1000) {
    return RADIO_ARGUMENT;
  }
  return receive(transport, timeout, ep, p, n);
}

RadioError radio_data_try(RadioTransport *transport,
                          uint8_t ep,
                          const uint8_t *p,
                          size_t n) {
  if (!transport || !transport->link || !p ||
      (n < 24 && !(n == 2 && p[0] == 0 && p[1] == 2)) || n > 1536 || !ep ||
      ep >= RADIO_ENDPOINTS || !transport->result.wmi_ready ||
      !transport->result.credit_size) {
    return RADIO_ARGUMENT;
  }
  const RadioEndpoint *endpoint = &transport->result.endpoints[ep];
  if (endpoint->service < 0x101 || endpoint->service > 0x104 ||
      n > endpoint->max_message) {
    return RADIO_HTC_SERVICE;
  }
  unsigned needed = (unsigned)(n + 6 + transport->result.credit_size - 1) /
                    transport->result.credit_size;
  bool restore_stream =
      endpoint->service == 0x101 && n != 2 && !transport->best_effort_stream;
  if (restore_stream) {
    // Reserve both submissions before doing any I/O. CREDIT still means the
    // caller's packet and its setup command have not been submitted. No RX is
    // pumped here, so timeout events cannot race the reservation on this owner.
    needed += (unsigned)(sizeof(best_effort_stream_body) + 8 +
                         transport->result.credit_size - 1) /
              transport->result.credit_size;
  }
  if (transport->result.credit_available < needed) {
    return RADIO_HTC_CREDITS;
  }
  if (restore_stream) {
    TRY(radio_control_try(transport,
                          5,
                          best_effort_stream_body,
                          sizeof(best_effort_stream_body)));
  }
  return send(transport, ep, p, n);
}

const char *radio_error_name(RadioError e) {
  static const char *const names[] = {"OK",
                                      "ARGUMENT",
                                      "UNSUPPORTED",
                                      "FW_SIZE",
                                      "FW_HASH",
                                      "FW_FORMAT",
                                      "CANCELLED",
                                      "SESSION_TIMEOUT",
                                      "SDIO_IO",
                                      "NOT_COLD",
                                      "BMI_CREDIT_TIMEOUT",
                                      "BMI_RESPONSE_TIMEOUT",
                                      "BMI_FORMAT",
                                      "TARGET_RANGE",
                                      "BOARD_TIMEOUT",
                                      "BOARD_INVALID",
                                      "HTC_TIMEOUT",
                                      "HTC_FORMAT",
                                      "HTC_SERVICE",
                                      "HTC_CREDITS",
                                      "WMI_TIMEOUT",
                                      "WMI_FORMAT",
                                      "WMI_COMMAND_ERROR",
                                      "TARGET_ERROR",
                                      "CHANNEL_LIST",
                                      "SCAN_TIMEOUT",
                                      "SCAN_FAILED",
                                      "NO_NETWORKS",
                                      "AP_NOT_FOUND",
                                      "AP_UNCONFIGURED"};
  return (unsigned)e < sizeof(names) / sizeof(*names) ? names[e] : "UNKNOWN";
}

const char *radio_stage_name(RadioStage s) {
  static const char *const names[] = {"FW VALIDATE",
                                      "COLD STATE",
                                      "BMI TARGET INFO",
                                      "RADIO CLOCKS",
                                      "HELPER LOAD",
                                      "HELPER EXECUTE",
                                      "MAIN FW LOAD",
                                      "DATASET LOAD",
                                      "BMI HANDOFF",
                                      "BOARD READY",
                                      "HTC READY WAIT",
                                      "HTC CONNECT",
                                      "HTC SETUP",
                                      "WMI READY WAIT",
                                      "CHANNEL QUERY",
                                      "SCAN",
                                      "SCAN COMPLETE"};
  return (unsigned)s < RADIO_STAGE_COUNT ? names[s] : "UNKNOWN";
}

const char *radio_htc_check_name(RadioHtcCheck check) {
  static const char *const names[] = {"NONE",
                                      "LOOKAHEAD",
                                      "LOOKAHEAD_MATCH",
                                      "HEADER",
                                      "ENDPOINT",
                                      "TRAILER",
                                      "CREDIT_REPORT",
                                      "READY_ENDPOINT",
                                      "READY_LENGTH",
                                      "READY_ID",
                                      "READY_CREDITS",
                                      "READY_CREDIT_SIZE",
                                      "READY_ENDPOINTS",
                                      "SERVICE"};
  return (unsigned)check < sizeof(names) / sizeof(*names) ? names[check]
                                                          : "UNKNOWN";
}

const char *radio_channel_check_name(RadioChannelCheck check) {
  static const char *const names[] = {
      "NONE", "STATE", "HEADER", "COUNT", "LENGTH", "FREQUENCY", "DUPLICATE"};
  return (unsigned)check < sizeof(names) / sizeof(*names) ? names[check]
                                                          : "UNKNOWN";
}
