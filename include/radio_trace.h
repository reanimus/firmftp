/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Native Makefile explicitly enables this only for diagnostic/debug builds.
// All translation units using RadioTransport must agree on this setting.
#ifndef FIRMFTP_RADIO_TRACE
#define FIRMFTP_RADIO_TRACE 0
#endif
#if FIRMFTP_RADIO_TRACE != 0 && FIRMFTP_RADIO_TRACE != 1
#error "FIRMFTP_RADIO_TRACE must be 0 or 1"
#endif

#if FIRMFTP_RADIO_TRACE
#include "event_log.h"
#define RADIO_TRACE_CAPACITY 8192u
#define RADIO_TRACE_PHASE_SCAN 254u
#define RADIO_TRACE_PHASE_BOOT 255u

typedef enum {
  RADIO_TRACE_BOOT,
  RADIO_TRACE_RESCAN_BEGIN,
  RADIO_TRACE_RESCAN_END,
  RADIO_TRACE_DRAIN_BEGIN,
  RADIO_TRACE_DRAIN_END,
  RADIO_TRACE_PHASE,
  RADIO_TRACE_COMMAND_BEGIN,
  RADIO_TRACE_COMMAND_END,
  RADIO_TRACE_DATA_BEGIN,
  RADIO_TRACE_DATA_END,
  RADIO_TRACE_DATA_RX,
  RADIO_TRACE_EVENT,
  RADIO_TRACE_IO_FAILURE,
  RADIO_TRACE_FAULT
} RadioTraceKind;

typedef struct {
  uint64_t ms;
  uint32_t sequence;
  uint32_t value;
  uint16_t generation;
  uint16_t id;
  uint16_t bytes;
  uint16_t available;
  uint16_t control_debt;
  uint16_t data_debt;
  uint8_t kind;
  uint8_t endpoint;
  uint8_t phase;
  uint8_t result;
} RadioTraceRecord;
_Static_assert(sizeof(RadioTraceRecord) == 32, "Bound radio trace storage");
_Static_assert(RADIO_TRACE_CAPACITY <= UINT16_MAX, "Trace indexes fit in u16");

// Metadata only, owned by the same application context as RadioTransport.
// No raw packets, key material, peer identifiers or filesystem ownership.
typedef struct {
  RadioTraceRecord records[RADIO_TRACE_CAPACITY];
  RadioTraceRecord before_rescan;
  uint64_t ticks;
  uint64_t status_ms;
  uint64_t rx_ms;
  uint32_t last_tick;
  uint32_t next_sequence;
  uint32_t overwritten;
  uint32_t status;
  uint32_t status_lookahead;
  uint32_t rx_lookahead;
  uint32_t status_reads;
  uint32_t cached_reads;
  uint32_t ordinary_tx;
  uint32_t last_tx_begin;
  uint32_t last_tx_end;
  uint32_t stream_timeouts;
  uint32_t malformed_timeouts;
  uint16_t head;
  uint16_t count;
  uint16_t generation;
  uint8_t phase;
  uint8_t lookahead_valid;
  uint8_t observed_streams;
  bool clock_valid;
  bool status_valid;
  bool rx_cached;
  bool before_rescan_valid;
  bool frozen;
  uint16_t mailbox_bytes;
  uint16_t mailbox_padded;
  uint16_t mailbox_completed;
} RadioTrace;

struct RadioTransport;
/** Update from the existing free-running timer; wraps are accumulated across
 * rescans. Calls must be more frequent than one 32-bit timer wrap. */
void radio_trace_clock(struct RadioTransport *transport, uint32_t ticks);
/** Append bounded metadata. Failure records freeze all capture until the next
 * full transport initialization; session cleanup and snapshots cannot erase it.
 */
void radio_trace_record(struct RadioTransport *transport,
                        RadioTraceKind kind,
                        uint16_t id,
                        size_t bytes,
                        uint8_t endpoint,
                        unsigned result,
                        uint32_t value);
void radio_trace_status(struct RadioTransport *transport, const uint8_t *regs);
void radio_trace_rx(struct RadioTransport *transport,
                    uint32_t lookahead,
                    bool cached);
/** Inspect only public WMI/EAPOL framing fields; never retain packet bodies. */
void radio_trace_event(struct RadioTransport *transport,
                       const uint8_t *packet,
                       size_t bytes);
void radio_trace_tx(struct RadioTransport *transport,
                    bool complete,
                    uint8_t endpoint,
                    const uint8_t *packet,
                    size_t bytes,
                    unsigned result);
void radio_trace_failure(struct RadioTransport *transport, unsigned error);
void radio_trace_data_rx(struct RadioTransport *transport,
                         uint8_t endpoint,
                         const uint8_t *packet,
                         size_t bytes);
const RadioTraceRecord *radio_trace_at(const RadioTrace *trace, unsigned index);
const char *radio_trace_kind_name(unsigned kind);
/** Best-effort DEBUG output inside the caller's diagnostic logging scope. */
void radio_trace_log(const struct RadioTransport *transport, EventLog *log);
#else
// Disabled hooks do not evaluate arguments and add no fields to the transport.
#define radio_trace_clock(...) ((void)0)
#define radio_trace_record(...) ((void)0)
#define radio_trace_status(...) ((void)0)
#define radio_trace_rx(...) ((void)0)
#define radio_trace_event(...) ((void)0)
#define radio_trace_tx(...) ((void)0)
#define radio_trace_data_rx(...) ((void)0)
#define radio_trace_failure(...) ((void)0)
#define radio_trace_log(...) ((void)0)
#endif
