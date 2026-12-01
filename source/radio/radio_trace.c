/* SPDX-License-Identifier: GPL-3.0-only */
#include "radio.h"
#if FIRMFTP_RADIO_TRACE
#include <string.h>

static uint16_t read16(const uint8_t *p) {
  return p[0] | (uint16_t)p[1] << 8;
}

static uint32_t read32(const uint8_t *p) {
  return read16(p) | (uint32_t)read16(p + 2) << 16;
}

static uint64_t trace_ms(const RadioTransport *transport) {
  return transport->link && transport->link->ticks_per_ms
             ? transport->trace.ticks / transport->link->ticks_per_ms
             : 0;
}

void radio_trace_clock(RadioTransport *transport, uint32_t ticks) {
  RadioTrace *trace = &transport->trace;
  if (trace->frozen) {
    return;
  }
  if (trace->clock_valid) {
    trace->ticks += (uint32_t)(ticks - trace->last_tick);
  }
  trace->last_tick = ticks;
  trace->clock_valid = true;
}

void radio_trace_record(RadioTransport *transport,
                        RadioTraceKind kind,
                        uint16_t id,
                        size_t bytes,
                        uint8_t endpoint,
                        unsigned result,
                        uint32_t value) {
  RadioTrace *trace = &transport->trace;
  if (trace->frozen) {
    return;
  }
  if (transport->link && transport->link->ticks) {
    radio_trace_clock(transport, transport->link->ticks(transport->link->ctx));
  }
  if (kind == RADIO_TRACE_BOOT) {
    trace->phase = RADIO_TRACE_PHASE_BOOT;
  } else if (kind == RADIO_TRACE_PHASE) {
    trace->phase = (uint8_t)id;
  } else if (kind == RADIO_TRACE_RESCAN_BEGIN) {
    trace->phase = RADIO_TRACE_PHASE_SCAN;
    if (trace->generation != UINT16_MAX) {
      ++trace->generation;
    }
  }
  RadioTraceRecord *record = &trace->records[trace->head];
  unsigned control_debt = 0, data_debt = 0;
  for (unsigned i = 1; i < RADIO_ENDPOINTS; ++i) {
    const RadioEndpoint *ep = &transport->result.endpoints[i];
    if (ep->service == 0x100) {
      control_debt += ep->debt;
    } else {
      data_debt += ep->debt;
    }
  }
  *record = (RadioTraceRecord){.ms = trace_ms(transport),
                               .sequence = ++trace->next_sequence,
                               .value = value,
                               .generation = trace->generation,
                               .id = id,
                               .bytes = (uint16_t)bytes,
                               .available = transport->result.credit_available,
                               .control_debt = (uint16_t)control_debt,
                               .data_debt = (uint16_t)data_debt,
                               .kind = (uint8_t)kind,
                               .endpoint = endpoint,
                               .phase = trace->phase,
                               .result = (uint8_t)result};
  if (kind == RADIO_TRACE_RESCAN_BEGIN) {
    trace->before_rescan = *record;
    trace->before_rescan_valid = true;
  }
  if (kind == RADIO_TRACE_COMMAND_BEGIN || kind == RADIO_TRACE_DATA_BEGIN) {
    trace->last_tx_begin = record->sequence;
  } else if ((kind == RADIO_TRACE_COMMAND_END ||
              kind == RADIO_TRACE_DATA_END) &&
             result == RADIO_OK) {
    trace->last_tx_end = record->sequence;
  }
  trace->head = (trace->head + 1) % RADIO_TRACE_CAPACITY;
  if (trace->count < RADIO_TRACE_CAPACITY) {
    ++trace->count;
  } else if (trace->overwritten != UINT32_MAX) {
    ++trace->overwritten;
  }
  if (kind == RADIO_TRACE_FAULT || kind == RADIO_TRACE_IO_FAILURE) {
    trace->frozen = true;
  }
}

void radio_trace_status(RadioTransport *transport, const uint8_t *regs) {
  RadioTrace *trace = &transport->trace;
  if (!trace->frozen) {
    trace->status_valid = true;
    trace->status_ms = trace_ms(transport);
    trace->status = read32(regs);
    trace->lookahead_valid = regs[5];
    // Preserve the public HTC header even when the target fault prevents RX.
    trace->status_lookahead = regs[5] & 1u ? read32(regs + 8) : 0;
    ++trace->status_reads;
  }
}

void radio_trace_rx(RadioTransport *transport,
                    uint32_t lookahead,
                    bool cached) {
  RadioTrace *trace = &transport->trace;
  if (!trace->frozen) {
    trace->rx_ms = trace_ms(transport);
    trace->rx_lookahead = lookahead;
    trace->rx_cached = cached;
    trace->cached_reads += cached;
  }
}

void radio_trace_event(RadioTransport *transport,
                       const uint8_t *packet,
                       size_t bytes) {
  if (bytes < 2 || transport->trace.frozen) {
    return;
  }
  uint16_t id = read16(packet);
  uint32_t value = 0;
  unsigned invalid = 0;
  if (id == 0x1004 || id == 0x100b) {
    return;  // Beacons and statistics must not evict the control history.
  }
  if (id == 0x1007) {
    // Pinned WMI_PSTREAM_TIMEOUT_EVENT: queue TX/RX, direction, class.
    bool valid = bytes == 6 && packet[5] < 4;
    invalid = !valid;
    if (valid) {
      value = read32(packet + 2);
      ++transport->trace.stream_timeouts;
      transport->trace.observed_streams &= ~(1u << packet[5]);
    } else {
      ++transport->trace.malformed_timeouts;
    }
  } else if (id == 0x1005 && bytes >= 5) {
    value = read16(packet + 2) | (uint32_t)packet[4] << 16;
  } else if (id == 0x1003) {
    if (bytes >= 12) {
      value = read16(packet + 2) | (uint32_t)packet[10] << 16;
    } else if (bytes == 9 || bytes == 11) {
      value = (uint32_t)packet[8] << 16;
    }
  }
  radio_trace_record(transport,
                     RADIO_TRACE_EVENT,
                     id,
                     bytes - 2,
                     transport->result.control_endpoint,
                     invalid,
                     value);
  if (id == 0x100d) {
    radio_trace_failure(transport, RADIO_TARGET_ERROR);
  }
}

// Public framing classification only; ordinary traffic cannot evict history.
static uint16_t data_category(const uint8_t *packet,
                              size_t bytes,
                              uint32_t *value) {
  if (bytes == 2 && packet[0] == 0 && packet[1] == 2) {
    return 1;  // WMI data SYNC.
  }
  if (bytes >= 31 &&
      !memcmp(packet + 16,
              (const uint8_t[]){0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e},
              8)) {
    *value = packet[25];  // EAPOL type and public Key Information flags.
    if (packet[25] == 3) {
      *value |= (uint32_t)((uint16_t)packet[29] << 8 | packet[30]) << 8;
    }
    return 2;
  }
  return 0;
}

void radio_trace_data_rx(RadioTransport *transport,
                         uint8_t endpoint,
                         const uint8_t *packet,
                         size_t bytes) {
  uint32_t value = 0;
  uint16_t category = data_category(packet, bytes, &value);
  if (category && !transport->trace.frozen) {
    radio_trace_record(
        transport, RADIO_TRACE_DATA_RX, category, bytes, endpoint, 0, value);
  }
}

void radio_trace_tx(RadioTransport *transport,
                    bool complete,
                    uint8_t endpoint,
                    const uint8_t *packet,
                    size_t bytes,
                    unsigned result) {
  if (transport->trace.frozen || !transport->result.wmi_ready) {
    return;
  }
  uint16_t id = 0;
  uint32_t value = 0;
  RadioTraceKind kind;
  if (endpoint == transport->result.control_endpoint && bytes >= 2) {
    id = read16(packet);
    kind = complete ? RADIO_TRACE_COMMAND_END : RADIO_TRACE_COMMAND_BEGIN;
    if (id == 5 && bytes == 65) {
      value = packet[58] | (uint32_t)packet[63] << 8;
      if (complete && result == RADIO_OK && packet[58] < 4) {
        transport->trace.observed_streams |= 1u << packet[58];
      }
    } else if ((id == 4 || id == 0x17) && bytes == 3) {
      value = packet[2];  // SYNC bitmap or deleted key index.
    } else if (id == 0x16 && bytes == 53) {
      // Key index, cipher and usage only. No key or replay-counter bytes.
      value = packet[2] | (uint32_t)packet[3] << 8 | (uint32_t)packet[4] << 16;
    }
    bytes -= 2;
  } else {
    kind = complete ? RADIO_TRACE_DATA_END : RADIO_TRACE_DATA_BEGIN;
    id = data_category(packet, bytes, &value);
    if (!id) {
      if (complete && result == RADIO_OK) {
        ++transport->trace.ordinary_tx;
      }
      return;
    }
  }
  radio_trace_record(transport, kind, id, bytes, endpoint, result, value);
}

void radio_trace_failure(RadioTransport *transport, unsigned error) {
  if (error == RADIO_IO || error == RADIO_HTC_FORMAT ||
      error == RADIO_HTC_SERVICE || error == RADIO_WMI_FORMAT ||
      error == RADIO_WMI_COMMAND_ERROR || error == RADIO_TARGET_ERROR) {
    radio_trace_record(transport, RADIO_TRACE_FAULT, 0, 0, 0, error, 0);
  }
}

const RadioTraceRecord *radio_trace_at(const RadioTrace *trace,
                                       unsigned index) {
  return index < trace->count
             ? &trace->records[(trace->head + RADIO_TRACE_CAPACITY -
                                trace->count + index) %
                               RADIO_TRACE_CAPACITY]
             : NULL;
}

const char *radio_trace_kind_name(unsigned kind) {
  static const char *const names[] = {"boot",
                                      "rescan-begin",
                                      "rescan-end",
                                      "drain-begin",
                                      "drain-end",
                                      "phase",
                                      "command-begin",
                                      "command-end",
                                      "data-begin",
                                      "data-end",
                                      "data-rx",
                                      "event",
                                      "io-failure",
                                      "fault"};
  return kind < sizeof(names) / sizeof(*names) ? names[kind] : "unknown";
}
#endif
