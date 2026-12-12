/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef __ARM9__
#include "service_log.h"

void service_log_ftp(EventLog *log, const FtpEvent *event_record) {
  unsigned long long id = (unsigned long long)event_record->session,
                     bytes = (unsigned long long)event_record->bytes;
  const char *kind = event_record->transfer == FTP_TRANSFER_UPLOAD ? "Upload"
                     : event_record->transfer == FTP_TRANSFER_DOWNLOAD
                         ? "Download"
                         : "Listing";
  switch (event_record->type) {
    case FTP_EVENT_CONNECTED:
      event_log(log,
                LOG_INFO,
                "FTP",
                "Client %llu connected from %u.%u.%u.%u; awaiting login",
                id,
                event_record->peer[0],
                event_record->peer[1],
                event_record->peer[2],
                event_record->peer[3]);
      break;
    case FTP_EVENT_LOGIN:
      event_log(log, LOG_INFO, "FTP", "Client %llu login successful", id);
      break;
    case FTP_EVENT_LOGIN_FAILED:
      event_log(log, LOG_WARN, "FTP", "Client %llu login failed", id);
      break;
    case FTP_EVENT_DISCONNECTED:
      event_log(log, LOG_INFO, "FTP", "Client %llu disconnected", id);
      break;
    case FTP_EVENT_BUSY:
      event_log(log,
                LOG_WARN,
                "FTP",
                "Connection refused: all session slots are busy");
      break;
    case FTP_EVENT_MALFORMED:
      event_log(log,
                LOG_WARN,
                "FTP",
                "Client %llu sent a malformed command; connection closed",
                id);
      break;
    case FTP_EVENT_UPLOAD_START:
      event_log(log,
                LOG_INFO,
                "FTP",
                "Client %llu receiving file: %s",
                id,
                event_record->path);
      break;
    case FTP_EVENT_DOWNLOAD_START:
      event_log(log,
                LOG_INFO,
                "FTP",
                "Client %llu sending file: %s",
                id,
                event_record->path);
      break;
    case FTP_EVENT_TRANSFER_DONE:
      event_log(
          log,
          event_record->transfer == FTP_TRANSFER_LIST ? LOG_DEBUG : LOG_INFO,
          "FTP",
          "Client %llu %s complete: %s (%llu bytes)",
          id,
          kind,
          event_record->path,
          bytes);
      break;
    case FTP_EVENT_TRANSFER_FAILED:
      // 0/226 are local cancellation/ABOR, not successful transfer completion.
      // Storage errors have their own ERROR event, including cleanup failures.
      if (event_record->code == 0 || event_record->code == 226) {
        event_log(log,
                  LOG_INFO,
                  "FTP",
                  "Client %llu %s cancelled: %s (%llu bytes)",
                  id,
                  kind,
                  event_record->path,
                  bytes);
      } else {
        event_log(log,
                  event_record->code == 451   ? LOG_ERROR
                  : event_record->code == 426 ? LOG_WARN
                                              : LOG_INFO,
                  "FTP",
                  "Client %llu %s failed: %s (%llu bytes; FTP result %d) - %s",
                  id,
                  kind,
                  event_record->path,
                  bytes,
                  event_record->code,
                  ftp_failure_reason(event_record->code,
                                     event_record->failure_op,
                                     event_record->failure_result));
      }
      break;
    case FTP_EVENT_SOCKET: {
      static const char *const names[] = {"passive listening",
                                          "data connected",
                                          "data rejected",
                                          "data error",
                                          "data locally aborted",
                                          "control peer closed",
                                          "control error"};
      if ((unsigned)event_record->socket >= sizeof(names) / sizeof(names[0])) {
        break;
      }
      event_log(log,
                event_record->socket == FTP_SOCKET_REJECT ||
                        event_record->socket == FTP_SOCKET_DATA_ERROR ||
                        event_record->socket == FTP_SOCKET_CONTROL_ERROR
                    ? LOG_WARN
                    : LOG_DEBUG,
                "FTP",
                "Client %llu %s (port %u; result %d; state %u)",
                id,
                names[event_record->socket],
                event_record->port,
                event_record->code,
                (unsigned)event_record->state);
      break;
    }
    case FTP_EVENT_MANAGED:
      event_log(log,
                LOG_INFO,
                "FTP",
                "Client %llu %s: %s",
                id,
                event_record->code == FTP_SET_TIME ? "set modification time"
                : event_record->code == FTP_MKDIR  ? "created directory"
                : event_record->code == FTP_RMDIR  ? "removed directory"
                : event_record->code == FTP_DELETE ? "deleted file"
                                                   : "renamed to",
                event_record->path);
      break;
    case FTP_EVENT_STORAGE_ERROR:
      event_log(
          log,
          LOG_ERROR,
          "storage",
          "Client %llu: %s (operation %u, result %d)",
          id,
          ftp_failure_reason(451, event_record->failure_op, event_record->code),
          (unsigned)event_record->failure_op,
          event_record->code);
      break;
  }
}

void service_log_attempt(EventLog *log,
                         SdioError radio,
                         RadioError boot,
                         WifiSessionError session,
                         RadioError transport,
                         bool clean,
                         bool served,
                         bool diagnostic) {
  if (clean && radio == SDIO_CANCELLED) {
    event_log(log,
              LOG_INFO,
              "network",
              served ? "Service stopped" : "Connection attempt cancelled");
    return;
  }
  if (!clean || radio != SDIO_OK) {
    event_log(log,
              LOG_ERROR,
              "network",
              "Service stopped: radio %s; resource cleanup %s",
              sdio_error_name(radio),
              clean ? "complete" : "failed");
    return;
  }
  if (diagnostic) {
    event_log(log,
              LOG_DEBUG,
              "network",
              "Diagnostic attempt ended: scan %s; network %s",
              radio_error_name(boot),
              wifi_error_name(session));
    return;
  }
  if (session == WIFI_CANCELLED || boot == RADIO_CANCELLED) {
    event_log(log,
              LOG_INFO,
              "network",
              served ? "Service stopped" : "Connection attempt cancelled");
    return;
  }
  if (boot == RADIO_OK && session == WIFI_OK) {
    event_log(log, LOG_INFO, "network", "Service stopped");
    return;
  }
  Recovery policy = {0};
  RecoveryStep next = recovery_next(&policy, boot, session, transport, true);
  if (next.action == RECOVERY_STOP) {
    event_log(log,
              LOG_ERROR,
              "network",
              "Connection stopped: scan %s; network %s",
              radio_error_name(boot),
              wifi_error_name(session));
    return;
  }
  if (next.action == RECOVERY_RESTART) {
    event_log(log,
              LOG_WARN,
              "network",
              "Radio communication stalled; restarting radio and retrying "
              "connection");
    return;
  }
  if (session == WIFI_TKIP_MIC_FAILURE) {
    event_log(
        log,
        LOG_WARN,
        "network",
        "TKIP integrity failure; disconnected for 60 seconds before retrying");
    return;
  }
  if (session == NET_IP_CONFLICT || session == NET_IP_TIMEOUT) {
    event_log(log,
              LOG_WARN,
              "network",
              session == NET_IP_CONFLICT
                  ? "Static IPv4 address is in use; check IP settings; retrying"
                  : "Static IPv4 address check timed out; retrying connection");
    return;
  }
  if (served) {
    event_log(log,
              LOG_WARN,
              "network",
              "Network connection lost; seeking reconnection");
    return;
  }
  if (boot == RADIO_NO_NETWORKS || boot == RADIO_AP_NOT_FOUND ||
      session == WIFI_NO_WPA2_AES_AP) {
    event_log(log,
              LOG_INFO,
              "network",
              "Configured network unavailable; will scan again");
    return;
  }
  if (session == WIFI_AUTH_FAILED || session == WIFI_AUTH_TIMEOUT ||
      session == WIFI_EAPOL_TIMEOUT) {
    event_log(log,
              LOG_WARN,
              "network",
              "Wi-Fi authentication failed; check network "
              "credentials/settings; retrying");
    return;
  }
  if (session == WIFI_DHCP_TIMEOUT) {
    event_log(log,
              LOG_WARN,
              "network",
              "No address received from DHCP; retrying connection");
    return;
  }
  event_log(log,
            LOG_INFO,
            "network",
            "Connection attempt failed (%s); retrying",
            wifi_error_name(session));
}

#endif /* ARM11 application logging only. */
