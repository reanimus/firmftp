/* SPDX-License-Identifier: GPL-3.0-only */
#include "runtime_stats.h"
#include "app_diagnostics.h"
#include <stdarg.h>
#include <stdio.h>

// EventLog owns filtering, bounded queues and best-effort snapshot semantics.
static void append_details(EventLog *log, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
static void append_details(EventLog *log, const char *format, ...) {
  va_list args;
  va_start(args, format);
  event_log_v(log, LOG_DEBUG, "details", format, args);
  va_end(args);
}

static void log_platform(EventLog *log, const AppDiagnostics *snapshot) {
  append_details(
      log,
      "Diagnostic counters at this "
      "checkpoint\nbuild=%s\nmodel=%s\nnetwork=%s\nauthentication=SEE_"
      "COUNTERS\nip=SEE_COUNTERS\nftp_writes=SEE_COUNTERS\n"
      "firmware_profile=ar6014-nwm-11264\nconfig_read_ok=%u "
      "export_root_ok_after=%u\ninput_edges=%lu\n"
      "radio_error=%u %s stage=%u %s elapsed_ticks=%lu quiesced=%u\n"
      "controller_revision=%04x ports=%04x ocr=%08lx rca=%04x\n"
      "cccr=%02x sd_revision=%02x caps=%02x functions=%u io_enable=%02x "
      "io_ready=%02x irq_enable=%02x bus=%02x\n"
      "vendor=%04x device=%04x identity_valid=%u common_cis=%06lx "
      "f0_max_block=%u\n"
      "chip_id=%08lx chip_id_valid=%u\n"
      "commands=%lu cmd52_read_bytes=%lu cmd52_write_bytes=%lu "
      "pio_read_bytes=%lu pio_write_bytes=%lu data_commands_ok=%lu\n"
      "last_command=%04x arg=%08lx response=%08lx status=%08lx "
      "error_status=%08lx\n",
      snapshot->build_id,
      snapshot->model,
      snapshot->network_mode,
      snapshot->config_read_ok,
      snapshot->storage_ready,
      (unsigned long)snapshot->input_count,
      snapshot->sdio->error,
      sdio_error_name(snapshot->sdio->error),
      snapshot->sdio->stage,
      sdio_stage_name(snapshot->sdio->stage),
      (unsigned long)snapshot->sdio->elapsed_ticks,
      snapshot->sdio->quiesced,
      snapshot->sdio->controller_revision,
      snapshot->sdio->controller_ports,
      (unsigned long)snapshot->sdio->ocr,
      snapshot->sdio->rca,
      snapshot->sdio->revision,
      snapshot->sdio->sd_revision,
      snapshot->sdio->capabilities,
      snapshot->sdio->num_functions,
      snapshot->sdio->io_enable,
      snapshot->sdio->io_ready,
      snapshot->sdio->irq_enable,
      snapshot->sdio->bus_interface,
      snapshot->sdio->vendor,
      snapshot->sdio->device,
      snapshot->sdio->identity_valid,
      (unsigned long)snapshot->sdio->common_cis,
      snapshot->sdio->function0_max_block,
      (unsigned long)snapshot->sdio->chip_id,
      snapshot->sdio->chip_id_valid,
      (unsigned long)snapshot->sdio->commands,
      (unsigned long)snapshot->sdio->direct_read_bytes,
      (unsigned long)snapshot->sdio->direct_write_bytes,
      (unsigned long)snapshot->sdio->pio_read_bytes,
      (unsigned long)snapshot->sdio->pio_write_bytes,
      (unsigned long)snapshot->sdio->data_commands_ok,
      snapshot->sdio->last_command,
      (unsigned long)snapshot->sdio->last_arg,
      (unsigned long)snapshot->sdio->last_response,
      (unsigned long)snapshot->sdio->last_status,
      (unsigned long)snapshot->sdio->last_error_status);
  append_details(log,
                 "sdio_cis_speed=%02x cis_max_hz=%lu data_clock_hz=%lu "
                 "data_clock_reg=%04x data_clock_verified=%u bus_width=%u\n",
                 snapshot->sdio->cis_speed,
                 (unsigned long)snapshot->sdio->cis_max_hz,
                 (unsigned long)snapshot->sdio->data_clock_hz,
                 snapshot->sdio->data_clock_reg,
                 snapshot->sdio->data_clock_verified,
                 snapshot->sdio->data_bus_width);

  append_details(
      log,
      "sdio_width_attempted=%u width_verified=%u bus_before=%02x "
      "bus_after=%02x caps_before=%02x caps_after=%02x host_option=%04x\n",
      snapshot->sdio->data_width_attempted,
      snapshot->sdio->data_width_verified,
      snapshot->sdio->width_bus_before,
      snapshot->sdio->width_bus_after,
      snapshot->sdio->width_caps_before,
      snapshot->sdio->width_caps_after,
      snapshot->sdio->data_option);

  append_details(
      log,
      "cis_headers=%u last_address=%06lx id=%02x length=%02x id_valid=%u "
      "length_valid=%u\n"
      "cis_empty_tuples=%u first_empty_address=%06lx first_empty_id=%02x\n",
      snapshot->sdio->cis_tuple_count,
      (unsigned long)snapshot->sdio->cis_tuple_address,
      snapshot->sdio->cis_tuple_id,
      snapshot->sdio->cis_tuple_length,
      snapshot->sdio->cis_tuple_id_valid,
      snapshot->sdio->cis_tuple_length_valid,
      snapshot->sdio->cis_empty_tuples,
      (unsigned long)snapshot->sdio->cis_first_empty_address,
      snapshot->sdio->cis_first_empty_id);

  for (unsigned i = 0; i < snapshot->sdio->num_functions && i < 7; ++i) {
    const SdioFunction *function = &snapshot->sdio->functions[i];
    append_details(
        log,
        "function=%u interface=%02x extended=%02x cis=%06lx block_size=%u\n",
        i + 1,
        function->interface_code,
        function->extended_interface,
        (unsigned long)function->cis,
        function->block_size);
  }
}

static bool log_radio(EventLog *log, const AppDiagnostics *snapshot) {
  const RadioResult *radio_result = &snapshot->transport->result;
  append_details(
      log,
      "bootstrap_attempted=%u firmware_io=%lu failed_blob=%u "
      "ssid_configured=%u\n"
      "bootstrap_error=%u %s stage=%u %s elapsed_ticks=%lu ticks_per_ms=%lu\n"
      "verified_blobs=%u firmware_mismatch_mask=%02x expanded_bytes=%lu "
      "uploaded_payload_bytes=%lu\n"
      "bmi_version=%08lx type=%lu commands=%lu last_cmd=%lu "
      "helper_result=%08lx\n"
      "board_before=%lu board_after=%lu board_pointer=%08lx\n"
      "htc_ready=%u wmi_ready=%u wmi_version=%08lx version12=%u version14=%u "
      "phy=%u\n"
      "credit_total=%u available=%u size=%u returned=%lu control_ep=%u "
      "max_eps=%u\n"
      "rx_packets=%lu tx_packets=%lu unknown_events=%lu last_event=%04x "
      "length=%u\n"
      "host_status=%02x cpu_status=%02x error_status=%02x count_status=%02x "
      "lookahead_valid=%02x\n"
      "scan_done=%u status=%lu channels=%u ap_count=%u target_count=%u "
      "bss_events=%u overflow=%u rejected_bss=%lu\n",
      snapshot->bootstrap_attempted,
      (unsigned long)snapshot->firmware_io,
      snapshot->failed_blob,
      snapshot->ssid_configured,
      radio_result->error,
      radio_error_name(radio_result->error),
      radio_result->stage,
      radio_stage_name(radio_result->stage),
      (unsigned long)radio_result->elapsed_ticks,
      (unsigned long)snapshot->ticks_per_ms,
      radio_result->verified_blobs,
      radio_result->firmware_mismatch_mask,
      (unsigned long)radio_result->expanded_bytes,
      (unsigned long)radio_result->upload_bytes,
      (unsigned long)radio_result->bmi_version,
      (unsigned long)radio_result->bmi_type,
      (unsigned long)radio_result->bmi_commands,
      (unsigned long)radio_result->bmi_last_command,
      (unsigned long)radio_result->helper_result,
      (unsigned long)radio_result->board_before,
      (unsigned long)radio_result->board_after,
      (unsigned long)radio_result->board_pointer,
      radio_result->htc_ready,
      radio_result->wmi_ready,
      (unsigned long)radio_result->wmi_version,
      radio_result->wmi_version12,
      radio_result->wmi_version14,
      radio_result->phy,
      radio_result->credit_total,
      radio_result->credit_available,
      radio_result->credit_size,
      (unsigned long)radio_result->credit_returned,
      radio_result->control_endpoint,
      radio_result->max_endpoints,
      (unsigned long)radio_result->rx_packets,
      (unsigned long)radio_result->tx_packets,
      (unsigned long)radio_result->unknown_events,
      radio_result->last_event,
      radio_result->last_event_size,
      radio_result->host_status,
      radio_result->cpu_status,
      radio_result->error_status,
      radio_result->count_status,
      radio_result->lookahead_valid,
      radio_result->scan_done,
      (unsigned long)radio_result->scan_status,
      radio_result->channel_count,
      radio_result->ap_count,
      radio_result->target_count,
      radio_result->bss_events,
      radio_result->ap_overflow,
      (unsigned long)radio_result->rejected_bss);

  append_details(
      log,
      "htc_check=%u %s lookahead=%08lx header_valid=%u header=%08lx "
      "control0=%02x control1=%02x\n"
      "htc_payload_bytes=%u control_valid=%u control_id=%04x ready_valid=%u "
      "ready_credits=%u ready_credit_size=%u ready_endpoints=%u\n",
      radio_result->htc.check,
      radio_htc_check_name(radio_result->htc.check),
      (unsigned long)radio_result->htc.lookahead,
      radio_result->htc.header_valid,
      (unsigned long)radio_result->htc.header,
      radio_result->htc.control[0],
      radio_result->htc.control[1],
      radio_result->htc.payload_bytes,
      radio_result->htc.control_valid,
      radio_result->htc.control_id,
      radio_result->htc.ready_valid,
      radio_result->htc.ready_credits,
      radio_result->htc.ready_credit_size,
      radio_result->htc.ready_endpoints);

  append_details(log,
                 "htc_service_valid=%u service_id=%04x status=%u endpoint=%u "
                 "maximum=%u\n",
                 radio_result->htc.service_valid,
                 radio_result->htc.service_id,
                 radio_result->htc.service_status,
                 radio_result->htc.service_endpoint,
                 radio_result->htc.service_max_message);

  append_details(log,
                 "channel_check=%u %s header_valid=%u byte0=%02x count=%u "
                 "payload_bytes=%u expected_bytes=%u\n"
                 "channel_entry_valid=%u index=%u frequency=%u\n",
                 radio_result->channel.check,
                 radio_channel_check_name(radio_result->channel.check),
                 radio_result->channel.header_valid,
                 radio_result->channel.reserved,
                 radio_result->channel.count,
                 radio_result->channel.payload_bytes,
                 radio_result->channel.expected_bytes,
                 radio_result->channel.entry_valid,
                 radio_result->channel.entry_index,
                 radio_result->channel.frequency);

  append_details(log,
                 "wmi_command_error_valid=%u command=%04x code=%u\n",
                 radio_result->wmi_command_error_valid,
                 radio_result->wmi_command_error_id,
                 radio_result->wmi_command_error_code);

  for (unsigned i = 0; i < radio_result->verified_blobs && i < 4; ++i) {
    const RadioBlobSpec *blob = &radio_profile()->blobs[i];
    uint8_t digest[32];
    char hash[65];
    if (!radio_sha256(
            snapshot->firmware->data[i], snapshot->firmware->size[i], digest)) {
      return false;
    }
    for (unsigned j = 0; j < 32; ++j) {
      snprintf(hash + 2 * j, 3, "%02x", digest[j]);
    }
    append_details(log,
                   "firmware=%s bytes=%lu sha256=%s\n",
                   blob->name,
                   (unsigned long)snapshot->firmware->size[i],
                   hash);
  }
  for (unsigned i = 1; i < RADIO_ENDPOINTS; ++i) {
    if (radio_result->endpoints[i].service) {
      append_details(log,
                     "endpoint=%u service=%04x maximum=%u debt=%u\n",
                     i,
                     radio_result->endpoints[i].service,
                     radio_result->endpoints[i].max_message,
                     radio_result->endpoints[i].debt);
    }
  }
  for (unsigned i = 0; i < radio_result->channel_count && i < RADIO_CHANNELS;
       ++i) {
    append_details(
        log, "channel_index=%u mhz=%u\n", i, radio_result->channels[i]);
  }
  for (unsigned i = 0; i < radio_result->ap_count; ++i) {
    append_details(
        log,
        "ap_index=%u mhz=%u rssi=%d privacy_rsn_bits=%u target_match=%u\n",
        i,
        radio_result->aps[i].frequency,
        radio_result->aps[i].rssi,
        radio_result->aps[i].security,
        radio_result->aps[i].target_match);
  }
  return true;
}

static void log_connection(EventLog *log, const AppDiagnostics *snapshot) {
  const WifiSessionResult *connection_result = snapshot->connection;
  append_details(
      log,
      "connection_attempted=%u error=%u %s stage=%u %s elapsed_ticks=%lu\n"
      "wifi_profile=nwm-host-auth1-configured-cipher-match8-directed\n"
      "mac_seen=%u profile_known=%u selected=%u mhz=%u rssi=%d rsn_caps=%04x "
      "compatible=%u\n"
      "bss_matches=%lu eligible_events=%lu malformed_rsn=%lu "
      "unsupported_security=%lu\n"
      "associated=%u eapol_m1=%u disconnect_submitted=%u control_frames=%lu "
      "data_frames=%lu ignored_data=%lu eapol_frames=%lu\n"
      "wifi_last_command=%04x bytes=%u last_event=%04x bytes=%u "
      "transport_error=%u\n"
      "command_error_valid=%u id=%04x code=%u disconnect_valid=%u reason=%u "
      "status=%u bytes=%u\n"
      "disconnect_full=%u declared_assoc_bytes=%u available_tail_bytes=%u\n"
      "assoc_bytes=%u beacon_ie_bytes=%u request_bytes=%u response_bytes=%u\n"
      "data_ep=%u info=%02x bytes=%u ethertype=%04x eapol_version=%u "
      "descriptor=%u key_info=%04x key_length=%u key_data_bytes=%u\n",
      snapshot->connection_attempted,
      connection_result->error,
      wifi_error_name(connection_result->error),
      connection_result->stage,
      wifi_stage_name(connection_result->stage),
      (unsigned long)connection_result->elapsed_ticks,
      connection_result->mac_seen,
      connection_result->profile_known,
      connection_result->selected,
      connection_result->selected_frequency,
      connection_result->selected_rssi,
      connection_result->rsn_capabilities,
      connection_result->security_compatible,
      (unsigned long)connection_result->bss_matches,
      (unsigned long)connection_result->eligible_events,
      (unsigned long)connection_result->malformed_rsn,
      (unsigned long)connection_result->unsupported_security,
      connection_result->associated,
      connection_result->eapol_m1,
      connection_result->disconnect_submitted,
      (unsigned long)connection_result->control_frames,
      (unsigned long)connection_result->data_frames,
      (unsigned long)connection_result->ignored_data,
      (unsigned long)connection_result->eapol_frames,
      connection_result->last_command,
      connection_result->last_command_bytes,
      connection_result->last_event,
      connection_result->last_event_bytes,
      connection_result->transport_error,
      connection_result->command_error_valid,
      connection_result->command_error_id,
      connection_result->command_error_code,
      connection_result->disconnect_valid,
      connection_result->disconnect_reason,
      connection_result->disconnect_status,
      connection_result->disconnect_bytes,
      connection_result->disconnect_full,
      connection_result->disconnect_assoc_bytes,
      connection_result->disconnect_tail_bytes,
      connection_result->assoc_bytes,
      connection_result->beacon_ie_bytes,
      connection_result->assoc_request_bytes,
      connection_result->assoc_response_bytes,
      connection_result->data_endpoint,
      connection_result->data_info,
      connection_result->data_bytes,
      connection_result->ethertype,
      connection_result->eapol_version,
      connection_result->descriptor,
      connection_result->key_info,
      connection_result->key_length,
      connection_result->key_data_bytes);

  const WifiTargetStats *stats = &connection_result->target_stats;
  append_details(
      log,
      "target_stats enabled=%u pending=%u disabled=%u requests=%lu "
      "reports=%lu timeouts=%lu misses=%u late_reports=%lu "
      "send_failures=%lu invalid_reports=%lu "
      "command_errors=%lu code=%u bytes=%u last_report_ms=%lu "
      "beacon_rssi=%d signal_valid=%u signal_dbm=%d signal_ms=%lu\n"
      "target_tx_packets=%lu failed=%lu retries=%lu "
      "target_rx_packets=%lu errors=%lu crc_errors=%lu key_misses=%lu "
      "decrypt_errors=%lu\n",
      stats->enabled,
      stats->pending,
      stats->disabled,
      (unsigned long)stats->requests,
      (unsigned long)stats->reports,
      (unsigned long)stats->timeouts,
      stats->misses,
      (unsigned long)stats->late_reports,
      (unsigned long)stats->send_failures,
      (unsigned long)stats->invalid_reports,
      (unsigned long)stats->command_errors,
      stats->command_error,
      stats->last_report_bytes,
      (unsigned long)stats->last_report_ms,
      stats->beacon_rssi,
      connection_result->signal_valid,
      connection_result->signal_dbm,
      (unsigned long)connection_result->signal_ms,
      (unsigned long)stats->tx_packets,
      (unsigned long)stats->tx_failed,
      (unsigned long)stats->tx_retries,
      (unsigned long)stats->rx_packets,
      (unsigned long)stats->rx_errors,
      (unsigned long)stats->rx_crc_errors,
      (unsigned long)stats->rx_key_misses,
      (unsigned long)stats->rx_decrypt_errors);

  append_details(log,
                 "data_check=%u %s length_present=%u declared=%u available=%u "
                 "llc_snap=%u snap_valid=%u snap_type=%04x padding=%u\n"
                 "padded_frames=%lu padding_bytes=%lu padded_arp_frames=%lu "
                 "padded_ip_frames=%lu\n",
                 connection_result->frame.check,
                 net_frame_check_name(connection_result->frame.check),
                 connection_result->frame.length_present,
                 connection_result->frame.declared,
                 connection_result->frame.available,
                 connection_result->frame.llc_snap,
                 connection_result->frame.snap_valid,
                 connection_result->frame.ethertype,
                 connection_result->frame.padding,
                 (unsigned long)connection_result->padded_frames,
                 (unsigned long)connection_result->padding_bytes,
                 (unsigned long)connection_result->padded_arp_frames,
                 (unsigned long)connection_result->padded_ip_frames);

  append_details(log,
                 "unsupported_llc=%lu unsupported_oui=%lu ignored_check=%u "
                 "ignored_declared=%u ignored_available=%u ignored_llc_snap=%u "
                 "ignored_padding=%u\n",
                 (unsigned long)connection_result->unsupported_llc,
                 (unsigned long)connection_result->unsupported_oui,
                 connection_result->ignored_frame.check,
                 connection_result->ignored_frame.declared,
                 connection_result->ignored_frame.available,
                 connection_result->ignored_frame.llc_snap,
                 connection_result->ignored_frame.padding);

  append_details(log,
                 "rx_polls=%lu rx_poll_ticks=%lu rx_poll_max_ticks=%lu "
                 "rx_poll_timeouts=%lu\n",
                 (unsigned long)connection_result->rx_polls,
                 (unsigned long)connection_result->rx_poll_ticks,
                 (unsigned long)connection_result->rx_poll_max_ticks,
                 (unsigned long)connection_result->rx_poll_timeouts);
}

static void log_authentication(EventLog *log, const AppDiagnostics *snapshot) {
  const WifiSessionResult *connection_result = snapshot->connection;
  append_details(log,
                 "device_nonce=%u entropy_error=%u %s entropy_words=%lu "
                 "entropy_ticks=%lu plaintext_config=%u\n",
                 snapshot->credential->device_nonce,
                 snapshot->credential->entropy.error,
                 wifi_entropy_error_name(snapshot->credential->entropy.error),
                 (unsigned long)snapshot->credential->entropy.words,
                 (unsigned long)snapshot->credential->entropy.elapsed_ticks,
                 snapshot->plaintext_credentials);

  const WifiAuthResult *auth = snapshot->auth;
  append_details(
      log,
      "credential_error=%u %s filesystem_error=%lu passphrase_derived=%u\n"
      "supplicant=hostap-4c3c58ba96d2 state=%d error=%u %s completed=%u "
      "ignored_eapol=%lu\n"
      "auth_heap_used=%lu auth_heap_high=%lu queued_keys=%lu queued_tx=%lu "
      "m2_submitted=%lu\n"
      "eapol_tx_frames=%lu eapol_tx_body_bytes=%lu group_key_submitted=%lu "
      "group_reply_submitted=%lu\n"
      "group_updates=%lu last_ticks=%lu max_ticks=%lu\n",
      snapshot->credential->error,
      wifi_credential_error_name(snapshot->credential->error),
      (unsigned long)snapshot->credential->filesystem_error,
      snapshot->credential->passphrase_derived,
      snapshot->auth_state,
      auth->error,
      wifi_auth_error_name(auth->error),
      snapshot->auth_completed,
      (unsigned long)snapshot->auth_dropped,
      (unsigned long)snapshot->auth_heap_used,
      (unsigned long)snapshot->auth_heap_high,
      (unsigned long)snapshot->auth_queued_keys,
      (unsigned long)snapshot->auth_queued_tx,
      (unsigned long)auth->m2_submitted,
      (unsigned long)connection_result->data_tx_frames,
      (unsigned long)connection_result->data_tx_bytes,
      (unsigned long)auth->group_keys_submitted,
      (unsigned long)auth->group2_submitted,
      (unsigned long)connection_result->group_updates,
      (unsigned long)connection_result->group_last_ticks,
      (unsigned long)connection_result->group_max_ticks);
}

static void log_network(EventLog *log, const AppDiagnostics *snapshot) {
  const WifiAuthResult *auth = snapshot->auth;
  const WifiSessionResult *connection_result = snapshot->connection;
  const NetIpResult *ip_result = snapshot->ip;
  append_details(
      log,
      "keys_ready=%u key_mask=%u m4_submitted=%lu keys_submitted=%lu "
      "sync_submitted=%lu\n"
      "ip_started=%u dhcp_lease=%u dhcp_state=%u dhcp_before_stop=%u "
      "dhcp_states_seen=%04x ip_stopped=%u address_cleared=%u "
      "static_ip=%u ip_conflict=%u\n"
      "ip_rx_frames=%lu rx_bytes=%lu rx_dropped=%lu tx_queued=%lu "
      "tx_submitted=%lu tx_bytes=%lu tx_discarded=%lu tx_full=%lu "
      "tx_depth=%u tx_high=%u idle_arp_queued=%lu idle_arp_failed=%lu\n"
      "arp_received=%lu icmp_received=%lu udp_received=%lu mem_used=%lu "
      "mem_high=%lu pbuf_used=%lu pbuf_high=%lu udp_used=%lu "
      "timeouts_used=%lu\n",
      auth->keys_ready,
      auth->key_mask,
      (unsigned long)auth->m4_submitted,
      (unsigned long)connection_result->keys_submitted,
      (unsigned long)connection_result->sync_submitted,
      ip_result->started,
      ip_result->lease_obtained,
      ip_result->dhcp_state,
      ip_result->dhcp_state_before_stop,
      ip_result->dhcp_states_seen,
      ip_result->stopped,
      ip_result->address_cleared,
      ip_result->static_address,
      ip_result->address_conflict,
      (unsigned long)ip_result->rx_frames,
      (unsigned long)ip_result->rx_bytes,
      (unsigned long)ip_result->rx_dropped,
      (unsigned long)ip_result->tx_queued,
      (unsigned long)ip_result->tx_submitted,
      (unsigned long)ip_result->tx_bytes,
      (unsigned long)ip_result->tx_discarded,
      (unsigned long)ip_result->tx_full,
      ip_result->tx_depth,
      ip_result->tx_high,
      (unsigned long)ip_result->idle_announcements_queued,
      (unsigned long)ip_result->idle_announcements_failed,
      (unsigned long)ip_result->arp_received,
      (unsigned long)ip_result->icmp_received,
      (unsigned long)ip_result->udp_received,
      (unsigned long)ip_result->mem_used,
      (unsigned long)ip_result->mem_high,
      (unsigned long)ip_result->pbuf_used,
      (unsigned long)ip_result->pbuf_high,
      (unsigned long)ip_result->udp_used,
      (unsigned long)ip_result->timeouts_used);
}

static void log_ftp(EventLog *log, const AppDiagnostics *snapshot) {
  const FtpResult *ftp = snapshot->ftp;
  append_details(
      log,
      "ftp_sessions=%lu logins=%lu login_failures=%lu commands=%lu "
      "malformed=%lu transfers=%lu aborts=%lu fs_errors=%lu stopped=%u\n"
      "ftp_read=%llu queued=%llu acked=%llu max_fs_ms=%lu "
      "skipped_entries=%lu\n",
      (unsigned long)ftp->sessions,
      (unsigned long)ftp->logins,
      (unsigned long)ftp->login_failures,
      (unsigned long)ftp->commands,
      (unsigned long)ftp->malformed,
      (unsigned long)ftp->transfers,
      (unsigned long)ftp->aborts,
      (unsigned long)ftp->fs_errors,
      ftp->stopped,
      (unsigned long long)ftp->file_read,
      (unsigned long long)ftp->queued,
      (unsigned long long)ftp->acked,
      (unsigned long)ftp->max_fs_ms,
      (unsigned long)ftp->skipped_entries);

  append_details(log,
                 "ftp_resume_prefix_copied=%llu\n",
                 (unsigned long long)ftp->prefix_copied);

  append_details(
      log,
      "ftp_writes_configured=%u unlocked=%u uploads=%lu received=%llu "
      "written=%llu synced=%llu retained_temps=%lu\n",
      snapshot->writes_configured,
      snapshot->writes_unlocked,
      (unsigned long)ftp->uploads,
      (unsigned long long)ftp->received,
      (unsigned long long)ftp->written,
      (unsigned long long)ftp->synced,
      (unsigned long)ftp->retained_temps);

  append_details(
      log,
      "attempts=%llu recent=%u rescans=%llu restarts=%llu input_error=%lu\n",
      (unsigned long long)snapshot->attempt_count,
      snapshot->attempt_kept,
      (unsigned long long)snapshot->rescans,
      (unsigned long long)snapshot->restarts,
      (unsigned long)snapshot->recovery_error);

  append_details(log,
                 "attempt_resource_highwater_scope=boot; ring/fs=attempt "
                 "recovery_data_discarded=%lu\n",
                 (unsigned long)snapshot->transport->recovery_discarded);

  for (unsigned i = 0; i < snapshot->attempt_kept; ++i) {
    const AppAttemptRecord *attempt = snapshot->recent_attempts[i];
    unsigned long long id = (unsigned long long)(snapshot->attempt_count -
                                                 snapshot->attempt_kept + i);
    append_details(log,
                   "attempt_timing=%llu kind=%u started_ms=%llu ended_ms=%llu "
                   "ready_ms=%llu wait_ms=%lu elapsed_ms=%llu\n",
                   id,
                   attempt->kind,
                   (unsigned long long)attempt->started,
                   (unsigned long long)attempt->ended,
                   (unsigned long long)attempt->ready,
                   (unsigned long)attempt->wait_ms,
                   (unsigned long long)(attempt->ended - attempt->started));
    append_details(
        log,
        "attempt=%llu radio=%u boot=%u session=%u served=%u clean=%u "
        "uploads=%lu written=%llu acked=%llu io_errors=%lu "
        "retained_temps=%lu\n",
        id,
        attempt->radio,
        attempt->boot,
        attempt->session,
        attempt->served,
        attempt->clean,
        (unsigned long)attempt->ftp.uploads,
        (unsigned long long)attempt->ftp.written,
        (unsigned long long)attempt->ftp.acked,
        (unsigned long)attempt->ftp.io_errors,
        (unsigned long)attempt->ftp.retained_temps);

    append_details(
        log,
        "attempt_resources=%llu mem_high=%lu pbuf_high=%lu tcp_high=%lu "
        "segments_high=%lu auth_high=%lu rx_ring_high=%lu fs_max_ms=%lu\n",
        id,
        (unsigned long)attempt->mem_high,
        (unsigned long)attempt->pbuf_high,
        (unsigned long)attempt->tcp_high,
        (unsigned long)attempt->segments_high,
        (unsigned long)attempt->auth_high,
        (unsigned long)attempt->ftp.rx_buffer_high,
        (unsigned long)attempt->ftp.max_fs_ms);
  }
  append_details(
      log,
      "ftp_rx_buffer_high=%lu rx_refused=%lu rx_retries=%lu write_jobs=%lu "
      "write_ms=%llu\n",
      (unsigned long)ftp->rx_buffer_high,
      (unsigned long)ftp->rx_refused,
      (unsigned long)ftp->rx_retries,
      (unsigned long)ftp->write_jobs,
      (unsigned long long)ftp->write_ms);
}

static void log_tcp(EventLog *log, const AppDiagnostics *snapshot) {
  const NetIpResult *ip_result = snapshot->ip;
  const TcpDiagResult *tcp = snapshot->tcp;
  append_details(
      log,
      "tcp_started=%u accepted=%u error=%u %s peer_fin=%u closing=%u done=%u "
      "stopped=%u secret_cleared=%u elapsed_ms=%lu\n"
      "stream_error=%u %s blocks=%lu bytes=%lu elapsed_ms=%lu minimum_ms=%lu "
      "done=%u\n"
      "tcp_received=%lu consumed=%lu queued=%lu acked=%lu refused=%lu "
      "busy=%lu pending=%u pending_high=%u\n"
      "tcp_rx_segments=%lu pcbs_used=%lu pcbs_high=%lu listeners=%lu "
      "segments_used=%lu segments_high=%lu\n",
      tcp->started,
      tcp->accepted,
      tcp->error,
      tcp_diag_error_name(tcp->error),
      tcp->peer_fin,
      tcp->closing,
      tcp->done,
      tcp->stopped,
      tcp->secret_cleared,
      (unsigned long)tcp->elapsed_ms,
      tcp->stream.error,
      test_stream_error_name(tcp->stream.error),
      (unsigned long)tcp->stream.blocks,
      (unsigned long)tcp->stream.bytes,
      (unsigned long)tcp->stream.elapsed_ms,
      (unsigned long)tcp->stream.minimum_ms,
      tcp->stream.done,
      (unsigned long)tcp->received,
      (unsigned long)tcp->consumed,
      (unsigned long)tcp->queued,
      (unsigned long)tcp->acked,
      (unsigned long)tcp->refused,
      (unsigned long)tcp->busy,
      tcp->pending,
      tcp->pending_high,
      (unsigned long)ip_result->tcp_received,
      (unsigned long)ip_result->tcp_used,
      (unsigned long)ip_result->tcp_high,
      (unsigned long)ip_result->tcp_listen_used,
      (unsigned long)ip_result->tcp_seg_used,
      (unsigned long)ip_result->tcp_seg_high);

  char hash[65];
  for (unsigned i = 0; i < 32; ++i) {
    snprintf(hash + 2 * i, 3, "%02x", tcp->stream.digest[i]);
  }
  append_details(log, "stream_sha256=%s", hash);
}

void app_diagnostics_log(EventLog *log,
                         const AppDiagnostics *snapshot,
                         const char *reason,
                         bool force) {
  if (!event_log_diagnostics_begin(log, force)) {
    return;
  }
  const FtpResult *live = snapshot->ftp;
  uint64_t uploads = snapshot->completed.uploads,
           transfers = snapshot->completed.transfers,
           written = snapshot->completed.written,
           synced = snapshot->completed.synced,
           acked = snapshot->completed.acked;
  if (live->running) {
    uploads += live->uploads;
    transfers += live->transfers;
    written += live->written;
    synced += live->synced;
    acked += live->acked;
  }
  event_log(log,
            LOG_INFO,
            "FTP",
            "%s totals: uploads %llu, transfers %llu; written %llu B, synced "
            "%llu B, download ACKed %llu B",
            reason,
            (unsigned long long)uploads,
            (unsigned long long)transfers,
            (unsigned long long)written,
            (unsigned long long)synced,
            (unsigned long long)acked);
  if (!event_log_enabled(log, LOG_DEBUG)) {
    event_log_diagnostics_end(log);
    return;
  }
  event_log(
      log, LOG_DEBUG, "diagnostics", "BEGIN detailed diagnostics: %s", reason);
#ifdef FIRMFTP_RUNTIME_STATS
  runtime_report(log, snapshot->ip);
#endif
  radio_trace_log(snapshot->transport, log);
  log_platform(log, snapshot);
  bool firmware_hashes_valid = log_radio(log, snapshot);
  if (firmware_hashes_valid) {
    log_connection(log, snapshot);
    log_authentication(log, snapshot);
    log_network(log, snapshot);
    log_ftp(log, snapshot);
    log_tcp(log, snapshot);
  }
  if (!firmware_hashes_valid) {
    event_log(log,
              LOG_WARN,
              "diagnostics",
              "Some diagnostic fields could not be formatted");
  }
  event_log(
      log, LOG_DEBUG, "diagnostics", "END detailed diagnostics: %s", reason);
  event_log_diagnostics_end(log);
}
