/* SPDX-License-Identifier: GPL-3.0-only */
#include "app_lifecycle.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static AppLifecycle lifecycle;
static FtpResult ftp;
static NetIpResult ip;
static AppAttemptOutcome outcome;

static void reset(void) {
  memset(&lifecycle, 0, sizeof(lifecycle));
  memset(&ftp, 0, sizeof(ftp));
  memset(&ip, 0, sizeof(ip));
  ftp.stopped = true;
  outcome = (AppAttemptOutcome){.ftp = &ftp, .ip = &ip, .storage_safe = true};
}

static void history_and_totals(void) {
  reset();
  ftp.uploads = 2;
  ftp.transfers = 3;
  ftp.written = 100;
  ftp.synced = 90;
  ftp.acked = 200;
  uint64_t served = 0;
  for (unsigned i = 0; i < 100000; ++i) {
    app_lifecycle_begin(&lifecycle, i, RECOVERY_RESCAN, i % 5000);
    if (i % 3 == 0) {
      assert(app_lifecycle_online(&lifecycle, i));
      ++served;
    }
    outcome.ended_ms = i + 10;
    const AppAttemptRecord *record = app_lifecycle_record(&lifecycle, &outcome);
    assert(record->started == i && record->ended == i + 10);
    assert(record->wait_ms == i % 5000 && record->clean);
    assert(lifecycle.count == i + 1);
    assert(lifecycle.kept == (i < RECOVERY_RECORDS ? i + 1 : RECOVERY_RECORDS));
    assert(lifecycle.completed.uploads == served * 2);
    assert(lifecycle.completed.transfers == served * 3);
    assert(lifecycle.completed.written == served * 100);
    assert(lifecycle.completed.synced == served * 90);
    assert(lifecycle.completed.acked == served * 200);
    for (unsigned j = 0; j < lifecycle.kept; ++j) {
      uint64_t id = i + 1 - lifecycle.kept + j;
      const AppAttemptRecord *saved = app_lifecycle_recent(&lifecycle, j);
      assert(saved->started == id && saved->ended == id + 10);
      assert(saved->served == (id % 3 == 0));
      assert(saved->ftp.acked == (saved->served ? 200u : 0u));
    }
    assert(!app_lifecycle_recent(&lifecycle, lifecycle.kept));
  }
  // Diagnostic IDs must not wrap at 32 bits. Record assignment clears reused
  // slots, including FTP totals left by previously served attempts.
  lifecycle.count = UINT32_MAX - 5;
  lifecycle.kept = 0;
  for (unsigned i = 0; i < 100; ++i) {
    app_lifecycle_begin(&lifecycle, i, RECOVERY_RESTART, 2000);
    const AppAttemptRecord *record = app_lifecycle_record(&lifecycle, &outcome);
    assert(!record->served && !record->ftp.acked && !record->ready);
  }
  assert(lifecycle.count == (uint64_t)UINT32_MAX + 95);
  for (unsigned i = 0; i < lifecycle.kept; ++i) {
    assert(app_lifecycle_recent(&lifecycle, i)->started ==
           100 - lifecycle.kept + i);
  }
}

static void readiness_and_policy(void) {
  reset();
  assert(app_lifecycle_next(&lifecycle, RADIO_OK).action == RECOVERY_STOP);
  assert(!app_lifecycle_recent(&lifecycle, 0));
  app_lifecycle_quiesced(&lifecycle, SDIO_CONTROLLER_ERROR, false);
  assert(!lifecycle.count);
  // Retry backoff survives begin; becoming ready resets only the backoff,
  // never lifetime retry counters or the first ready timestamp.
  const unsigned delays[] = {1000, 2000, 5000, 5000};
  for (unsigned i = 0; i < 4; ++i) {
    app_lifecycle_begin(&lifecycle, i * 10000, RECOVERY_RESCAN, 17);
    outcome.boot = RADIO_AP_NOT_FOUND;
    app_lifecycle_record(&lifecycle, &outcome);
    RecoveryStep next = app_lifecycle_next(&lifecycle, RADIO_OK);
    assert(next.action == RECOVERY_RESCAN && next.wait_ms == delays[i]);
  }
  assert(lifecycle.recovery.retries == 4);
  app_lifecycle_begin(&lifecycle, 0, RECOVERY_RESCAN, 33);
  assert(app_lifecycle_online(&lifecycle, 0));
  assert(!app_lifecycle_online(&lifecycle, 100));
  assert(!lifecycle.current.ready_ms && lifecycle.current.served);
  assert(!lifecycle.recovery.backoff && lifecycle.recovery.retries == 4);
  outcome.boot = RADIO_OK;
  outcome.session = WIFI_DISCONNECTED;
  app_lifecycle_record(&lifecycle, &outcome);
  RecoveryStep next = app_lifecycle_next(&lifecycle, RADIO_OK);
  assert(next.action == RECOVERY_RESCAN && next.wait_ms == 1000);

  app_lifecycle_begin(&lifecycle, 1000, RECOVERY_RESCAN, 1000);
  outcome.session = WIFI_TRANSPORT;
  app_lifecycle_record(&lifecycle, &outcome);
  next = app_lifecycle_next(&lifecycle, RADIO_HTC_CREDITS);
  assert(next.action == RECOVERY_RESTART && next.wait_ms == 2000);
  assert(lifecycle.recovery.restarts == 1);

  app_lifecycle_begin(&lifecycle, 2000, RECOVERY_RESTART, 2000);
  outcome.session = WIFI_TKIP_MIC_FAILURE;
  app_lifecycle_record(&lifecycle, &outcome);
  next = app_lifecycle_next(&lifecycle, RADIO_OK);
  assert(next.action == RECOVERY_RESCAN && next.wait_ms == 60000);
  assert(lifecycle.recovery.backoff == 2);
  outcome.session = WIFI_CANCELLED;
  app_lifecycle_begin(&lifecycle, 3000, RECOVERY_RESCAN, 60000);
  app_lifecycle_record(&lifecycle, &outcome);
  next = app_lifecycle_next(&lifecycle, RADIO_OK);
  assert(next.action == RECOVERY_STOP && !next.wait_ms);
}

static void ownership_and_outer_quiesce(void) {
  // Every owned resource independently prevents a retry. Historical I/O errors
  // alone do not imply retained owners; successful quiesce cannot repair one.
  for (unsigned failure = 0; failure < 10; ++failure) {
    reset();
    app_lifecycle_begin(&lifecycle, 10, RECOVERY_STOP, 0);
    assert(app_lifecycle_online(&lifecycle, 20));
    ftp.uploads = 3;
    ftp.io_errors = 7;
    outcome.session = WIFI_DISCONNECTED;
    switch (failure) {
      case 0:
        outcome.storage_safe = false;
        break;
      case 1:
        outcome.auth_heap_used = 1;
        break;
      case 2:
        ftp.running = true;
        break;
      case 3:
        ftp.session = true;
        break;
      case 4:
        ftp.stopped = false;
        break;
      case 5:
        ip.mem_used = 1;
        break;
      case 6:
        ip.pbuf_used = 1;
        break;
      case 7:
        ip.tcp_used = 1;
        break;
      case 8:
        ip.tcp_listen_used = 1;
        break;
      case 9:
        ip.tcp_seg_used = 1;
        break;
    }
    const AppAttemptRecord *record = app_lifecycle_record(&lifecycle, &outcome);
    assert(!record->clean && record->ftp.io_errors == 7);
    assert(app_lifecycle_next(&lifecycle, RADIO_OK).action == RECOVERY_STOP);
    assert(!lifecycle.recovery.retries);
    app_lifecycle_quiesced(&lifecycle, SDIO_OK, true);
    assert(!record->clean && lifecycle.completed.uploads == 3 &&
           lifecycle.count == 1);
  }
  reset();
  app_lifecycle_begin(&lifecycle, 1, RECOVERY_STOP, 0);
  app_lifecycle_online(&lifecycle, 2);
  ftp.uploads = 3;
  ftp.io_errors = 7;
  outcome.session = WIFI_DISCONNECTED;
  const AppAttemptRecord *record = app_lifecycle_record(&lifecycle, &outcome);
  assert(record->clean);
  assert(app_lifecycle_next(&lifecycle, RADIO_OK).action == RECOVERY_RESCAN);
  app_lifecycle_quiesced(&lifecycle, SDIO_CONTROLLER_ERROR, false);
  assert(record->radio == SDIO_CONTROLLER_ERROR && !record->clean);
  assert(lifecycle.completed.uploads == 3 && lifecycle.count == 1);
  assert(app_lifecycle_next(&lifecycle, RADIO_OK).action == RECOVERY_STOP);

  // A join that never served FTP may see an old stopped=false counter, but it
  // must neither inherit old transfer totals nor require old service teardown.
  reset();
  ftp.stopped = false;
  ftp.uploads = 99;
  ip.mem_high = 12;
  ip.pbuf_high = 13;
  ip.tcp_high = 14;
  ip.tcp_seg_high = 15;
  outcome.auth_heap_high = 16;
  outcome.boot = RADIO_AP_NOT_FOUND;
  app_lifecycle_begin(&lifecycle, 1, RECOVERY_STOP, 0);
  record = app_lifecycle_record(&lifecycle, &outcome);
  assert(record->clean && !record->served && !record->ftp.uploads);
  assert(!lifecycle.completed.uploads);
  assert(record->mem_high == 12 && record->pbuf_high == 13 &&
         record->tcp_high == 14);
  assert(record->segments_high == 15 && record->auth_high == 16);
}

int main(void) {
  history_and_totals();
  readiness_and_policy();
  ownership_and_outer_quiesce();
  puts(
      "Application attempts: bounded history/totals, ready/retry timing, owner "
      "gates and outer SDIO cleanup PASS");
}
