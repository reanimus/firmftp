/* SPDX-License-Identifier: GPL-3.0-only */
#include "radio.h"
#if FIRMFTP_RADIO_TRACE

// Conservative per-record text allowance plus summary/other diagnostics.
_Static_assert(LOG_QUEUE >= RADIO_TRACE_CAPACITY * 256u + 64u * 1024u,
               "File FIFO must accommodate a complete radio snapshot");

static void log_record(EventLog *log,
                       const char *label,
                       const RadioTraceRecord *record) {
  event_log(log,
            LOG_DEBUG,
            "radio trace",
            "%s #%lu +%llu ms gen=%u phase=%u %s id=%04x bytes=%u ep=%u "
            "result=%u value=%08lx credit=%u debt=%u/%u",
            label,
            (unsigned long)record->sequence,
            (unsigned long long)record->ms,
            record->generation,
            record->phase,
            radio_trace_kind_name(record->kind),
            record->id,
            record->bytes,
            record->endpoint,
            record->result,
            (unsigned long)record->value,
            record->available,
            record->control_debt,
            record->data_debt);
}

void radio_trace_log(const RadioTransport *transport, EventLog *log) {
  const RadioTrace *trace = &transport->trace;
  if (!event_log_enabled(log, LOG_DEBUG) || !trace->count) {
    return;
  }
  event_log(log,
            LOG_DEBUG,
            "radio trace",
            "v1 frozen=%u records=%u overwritten=%lu ordinary_tx=%lu "
            "stream_timeouts=%lu malformed_timeouts=%lu observed_streams=%02x "
            "last_tx_begin=%lu last_tx_end=%lu",
            trace->frozen,
            trace->count,
            (unsigned long)trace->overwritten,
            (unsigned long)trace->ordinary_tx,
            (unsigned long)trace->stream_timeouts,
            (unsigned long)trace->malformed_timeouts,
            trace->observed_streams,
            (unsigned long)trace->last_tx_begin,
            (unsigned long)trace->last_tx_end);
  event_log(log,
            LOG_DEBUG,
            "radio trace",
            "status_valid=%u +%llu ms status=%08lx lookahead_valid=%02x "
            "pending=%08lx reads=%lu rx=+%llu ms cached=%u header=%08lx "
            "cached_reads=%lu mailbox=%u padded=%u completed=%u",
            trace->status_valid,
            (unsigned long long)trace->status_ms,
            (unsigned long)trace->status,
            trace->lookahead_valid,
            (unsigned long)trace->status_lookahead,
            (unsigned long)trace->status_reads,
            (unsigned long long)trace->rx_ms,
            trace->rx_cached,
            (unsigned long)trace->rx_lookahead,
            (unsigned long)trace->cached_reads,
            trace->mailbox_bytes,
            trace->mailbox_padded,
            trace->mailbox_completed);
  if (trace->before_rescan_valid) {
    log_record(log, "boundary", &trace->before_rescan);
  }
  // Formatting has no radio callbacks. Copy each record before logging because
  // display/storage pumping must never expose a borrowed ring entry to reentry.
  unsigned count = trace->count;
  for (unsigned i = 0; i < count; ++i) {
    RadioTraceRecord record = *radio_trace_at(trace, i);
    log_record(log, "record", &record);
  }
}
#endif
