/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_lifecycle.h"

void app_lifecycle_begin(AppLifecycle *lifecycle,
                         uint64_t now_ms,
                         RecoveryAction kind,
                         uint32_t wait_ms) {
  lifecycle->current.started_ms = now_ms;
  lifecycle->current.ready_ms = 0;
  lifecycle->current.wait_ms = wait_ms;
  lifecycle->current.kind = kind;
  lifecycle->current.served = false;
}

bool app_lifecycle_online(AppLifecycle *lifecycle, uint64_t now_ms) {
  bool first = !lifecycle->current.served;
  if (first) {
    lifecycle->current.ready_ms = now_ms;
  }
  lifecycle->current.served = true;
  recovery_online(&lifecycle->recovery);
  return first;
}

const AppAttemptRecord *app_lifecycle_record(AppLifecycle *lifecycle,
                                             const AppAttemptOutcome *outcome) {
  AppAttemptRecord *record =
      &lifecycle->history[lifecycle->count % RECOVERY_RECORDS];
  ++lifecycle->count;
  if (lifecycle->kept < RECOVERY_RECORDS) {
    ++lifecycle->kept;
  }
  *record = (AppAttemptRecord){
      .started = lifecycle->current.started_ms,
      .ended = outcome->ended_ms,
      .ready = lifecycle->current.ready_ms,
      .wait_ms = lifecycle->current.wait_ms,
      .kind = lifecycle->current.kind,
      .radio = outcome->radio,
      .boot = outcome->boot,
      .session = outcome->session,
      .served = lifecycle->current.served,
      .clean = recovery_owners_drained(lifecycle->current.served,
                                       outcome->ftp,
                                       outcome->ip,
                                       outcome->auth_heap_used,
                                       outcome->storage_safe),
      .mem_high = outcome->ip->mem_high,
      .pbuf_high = outcome->ip->pbuf_high,
      .tcp_high = outcome->ip->tcp_high,
      .segments_high = outcome->ip->tcp_seg_high,
      .auth_high = outcome->auth_heap_high,
  };
  // Failed scans/joins never own the previous service's transfer counters.
  if (record->served) {
    record->ftp = *outcome->ftp;
    lifecycle->completed.uploads += outcome->ftp->uploads;
    lifecycle->completed.transfers += outcome->ftp->transfers;
    lifecycle->completed.written += outcome->ftp->written;
    lifecycle->completed.synced += outcome->ftp->synced;
    lifecycle->completed.acked += outcome->ftp->acked;
  }
  return record;
}

const AppAttemptRecord *app_lifecycle_recent(const AppLifecycle *lifecycle,
                                             unsigned index) {
  if (index >= lifecycle->kept) {
    return NULL;
  }
  return &lifecycle->history[(lifecycle->count - lifecycle->kept + index) %
                             RECOVERY_RECORDS];
}

RecoveryStep app_lifecycle_next(AppLifecycle *lifecycle,
                                RadioError transport_error) {
  if (!lifecycle->kept) {
    return (RecoveryStep){RECOVERY_STOP, 0};
  }
  const AppAttemptRecord *record =
      app_lifecycle_recent(lifecycle, lifecycle->kept - 1);
  return recovery_next(&lifecycle->recovery,
                       record->boot,
                       record->session,
                       transport_error,
                       record->clean);
}

void app_lifecycle_quiesced(AppLifecycle *lifecycle,
                            SdioError radio,
                            bool quiesced) {
  if (lifecycle->kept) {
    AppAttemptRecord *record =
        &lifecycle->history[(lifecycle->count - 1) % RECOVERY_RECORDS];
    record->radio = radio;
    record->clean &= quiesced;
  }
}
