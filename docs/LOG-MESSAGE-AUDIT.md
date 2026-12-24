# Log message audit

SOURCE_REVIEWED — current user-facing severity policy and message templates.
Hardware coverage is summarized in [release guidance](RELEASE.md); exact build
identities belong to bundle manifests and private test records. C `%` placeholders
represent values, not literal output; no private values are included.

Firmware compatibility: `WARN`, source `firmware`, once after successful SD or NAND loading
when any blob differs from its reference fingerprint:
`Wi-Fi firmware differs from the tested version; compatibility may be affected`.
The ordinary display/file level filters apply. The diagnostic firmware rows show
actual loaded sizes/hashes; `firmware_mismatch_mask` identifies differing blobs.

Static IPv4 adds these messages (source `network`):

| Level | Message | When |
| --- | --- | --- |
| INFO | `Checking configured static IPv4 address` | Once per static connection attempt, before ACD. |
| WARN | `Static IPv4 address is in use; check IP settings; retrying` | An ACD conflict requires relinquishing the configured address. |
| WARN | `Static IPv4 address check timed out; retrying connection` | Static checking exceeds its attempt deadline. |

`STATIC IP CHECK` / `STATIC IP READY` are DEBUG stage messages. The existing INFO
ready message includes the selected IPv4 address and FTP port in either mode.
DEBUG snapshots additionally include `static_ip` and `ip_conflict` flags.

mDNS discovery adds these messages (source `network`, once per observed state change):

| Level | Message | When |
| --- | --- | --- |
| INFO | `FTP discoverable at %s.local:%u` | Name probing succeeds for the listening FTP server. |
| WARN | `mDNS name conflict; choose another mdns_hostname; FTP by IP remains available` | Another host claims the hostname/service during probing. |
| WARN | `mDNS unavailable; FTP by IP remains available` | Registration fails, such as insufficient responder memory. |

Discovery emits no routine per-query or per-packet messages. An announcement
confirms local probing, not that a particular client/AP received the multicast.

## Severity policy

| Level | Meaning and current use |
| --- | --- |
| ERROR | Something went wrong: terminal connection failure, unsafe cleanup, filesystem or logging failure. |
| WARN | Unexpected but potentially recoverable: lost connection, stalled radio recovery, likely authentication/DHCP configuration trouble, rejected login/malformed command, busy server, interrupted data transfer, event queue overflow. |
| INFO | User-facing activity: boot, Wi-Fi starting/scanning/connecting/outcome, service ready/stopping/stopped, FTP client connection/login success/disconnect, incoming/outgoing files and their outcomes, write unlock, exit transfer totals, shutdown. |
| DEBUG | SDIO/firmware/HTC/WMI/EAPOL/DHCP/key-update progress, configuration and log-close details, completed-attempt internals, successful directory listings, and full diagnostic snapshots. |

`log_level=info` remains the default. Each level includes more severe records.
The shared fallback is overridden independently by `log_display_level` and
`log_file_level`, regardless of INI order. `log_file=0` disables only the file.
Before valid configuration, the screen starts with INFO; retained early entries
replay using the file threshold before the display filter prunes them. File-only
records bypass screen history and redraws. The Diagnostics action explicitly forces the full snapshot
on both enabled outputs without changing their filters. Exit respects each filter.
No per-packet/chunk/command producer or periodic statistics/snapshot producer is enabled.

Stage severity is explicitly assigned: normal progress defaults DEBUG and failure
sites call the ERROR wrapper. It is no longer inferred from words like SAFE STOP.
Local cancellation emits INFO, not a warning. Routine rekey stages are DEBUG and
restoring the FTP_SERVING stage does not announce a new INFO connection.

## Event templates

All records normally use `[seconds.milliseconds][E/W/I/D] component: message`.
The level expression is shown exactly where a template has conditional severity.
`details` fields and individual stage names are expanded in the tables below.

| ID | Level | Component | Exact template or alternatives | Trigger / source |
| --- | --- | --- | --- | --- |
| E01 | `level` | state | `%s (result %lu)` | Explicit level: progress DEBUG, failure ERROR. See state table. No substring classification. [source](../source/arm11/main.c) |
| E02 | `INFO` | service | `Stopping service` | Once when normal shutdown is accepted. [source](../source/arm11/main.c) |
| E03 | `unlocked?INFO:WARN` | FTP | `Local write unlock %s (%s uploads)` | Allow changes UI action while the FTP server is running and no shutdown is latched; INFO on accepted unlock, WARN on refusal. [source](../source/arm11/main.c) |
| E03a | INFO | FTP | `File changes locked; active operations may finish` | Protect files UI action while serving and unlocked; new mutations are refused immediately. [source](../source/arm11/main.c) |
| E03b | WARN | FTP | `File changes stay locked while the battery is low; connect the charger` | Allow changes UI action while the low-battery lock is in force. The UI disables the button, so this covers a tap queued before the lock. [source](../source/arm11/main.c) |
| E04 | `INFO` | network | `Scanning for Wi-Fi networks` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/arm11/main.c) |
| E05 | `INFO` | network | `Connected; FTP service ready at %u.%u.%u.%u:%u` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/arm11/main.c) |
| E06 | `INFO` | network | `Connecting to configured network` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/arm11/main.c) |
| E07 | `DEBUG` | recovery | `Attempt %llu ended: radio %s, scan %s, session %s; served %s, cleanup %s` | DEBUG per completed attempt; high-level outcome is a separate network message. [source](../source/arm11/main.c) |
| E08 | `INFO` | network | `Starting Wi-Fi` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/arm11/main.c) |
| E09 | `INFO` | FTP | `%s totals: uploads %llu, transfers %llu; written %llu B, synced %llu B, download ACKed %llu B` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/arm11/app_diagnostics.c) |
| E10 | `DEBUG` | diagnostics | `BEGIN detailed diagnostics: %s` | Snapshot start: manual diagnostics bypasses filtering; exit respects configured thresholds. [source](../source/arm11/app_diagnostics.c) |
| E11 | `WARN` | diagnostics | `Some diagnostic fields could not be formatted` | Firmware hashing failed while formatting a snapshot; remaining details are skipped, but the snapshot is closed normally. [source](../source/arm11/app_diagnostics.c) |
| E12 | `DEBUG` | diagnostics | `END detailed diagnostics: %s` | Snapshot end; same manual/exit filtering behavior as BEGIN. [source](../source/arm11/app_diagnostics.c) |
| E13 | `WARN` | logging | `FTP event queue full; %llu event(s) omitted` | Configuration details once at DEBUG; queue overflow WARN when omitted-event count increases. [source](../source/arm11/main.c) |
| E14 | `INFO` | boot | `firmftp %s; console %s` | Once per boot. [source](../source/arm11/main.c) |
| E14a | `DEBUG` / `WARN` | system | `New 3DS: %u MHz, L2 %s (boost requested: %s)` | New models only, after configuration and changed saves. WARN if the requested mode is unavailable. [source](../source/arm11/main.c) |
| E15 | `INFO` | shutdown | `Shutting down` | Once on graceful shutdown. [source](../source/arm11/main.c) |
| E15a | `WARN` | shutdown | `Emergency shutdown (%s)` | Once during the emergency log flush, subject to the file threshold. The cause is `POWER held` or `battery critical`. [source](../source/arm11/log_native.c) |
| E15b | `WARN` | storage | `SD card marked dirty. Check it for errors on a computer.` | Once after log configuration if the SD volume boot sector or any FAT copy indicated an unclean volume at mount. [source](../source/arm11/main.c) |
| E15c | `ERROR` | storage | `SD card ejected unsafely` | On-screen only, after service teardown. [source](../source/arm11/main.c) |
| E16 | `INFO` | FTP | `Client %llu connected from %u.%u.%u.%u; awaiting login` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E17 | `INFO` | FTP | `Client %llu login successful` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E18 | `WARN` | FTP | `Client %llu login failed` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E19 | `INFO` | FTP | `Client %llu disconnected` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E20 | `WARN` | FTP | `Connection refused: all session slots are busy` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E21 | `WARN` | FTP | `Client %llu sent a malformed command; connection closed` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E22 | `INFO` | FTP | `Client %llu receiving file: %s` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E23 | `INFO` | FTP | `Client %llu sending file: %s` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E24 | `e->transfer==FTP_TRANSFER_LIST?DEBUG:INFO` | FTP | `Client %llu %s complete: %s (%llu bytes)` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E25 | `INFO` | FTP | `Client %llu %s cancelled: %s (%llu bytes)` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E26 | `e->code==451?ERROR:e->code==426?WARN:INFO` | FTP | `Client %llu %s failed: %s (%llu bytes; FTP result %d) - %s` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E27 | `e->socket==FTP_SOCKET_REJECT\|\|e->socket==FTP_SOCKET_DATA_ERROR\|\|e->socket==FTP_SOCKET_CONTROL_ERROR?WARN:DEBUG` | FTP | `Client %llu %s (port %u; result %d; state %u)` | Session/file lifecycle event or explicit/exit totals; no packet/chunk/command tracing. [source](../source/service_log.c) |
| E28 | `ERROR` | storage | `Client %llu: %s (operation %u, result %d)` | Filesystem operation failure; no command text or credentials. [source](../source/service_log.c) |
| E29 | `INFO` | network | `Service stopped OR Connection attempt cancelled` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E30 | `ERROR` | network | `Service stopped: radio %s; resource cleanup %s` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E31 | `DEBUG` | network | `Diagnostic attempt ended: scan %s; network %s` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E32 | `INFO` | network | `Service stopped OR Connection attempt cancelled` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E33 | `INFO` | network | `Service stopped` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E34 | `ERROR` | network | `Connection stopped: scan %s; network %s` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E35 | `WARN` | network | `Radio communication stalled; restarting radio and retrying connection` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E36 | `WARN` | network | `Network connection lost; seeking reconnection` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E37 | `INFO` | network | `Configured network unavailable; will scan again` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E38 | `WARN` | network | `Wi-Fi authentication failed; check network credentials/settings; retrying` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E39 | `WARN` | network | `No address received from DHCP; retrying connection` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E40 | `INFO` | network | `Connection attempt failed (%s); retrying` | On a real connection/attempt outcome. Scanning is per scan; connecting is per association attempt; ready only once per serving attempt, not after a rekey. [source](../source/service_log.c) |
| E41 | `DEBUG` | logging | `Display %s; file %s (%s); scrollback %lu bytes` | Configuration details once at DEBUG; queue overflow WARN when omitted-event count increases. [source](../source/arm11/log_native.c) |
| E42 | `ERROR` | log file | `Flush deadline reached; SD logging stopped` | Failure is screen-only after sink failure; successful close DEBUG is also screen-only. [source](../source/arm11/log_native.c) |
| E43 | `ERROR` | log file | `%s failed (result %d); SD logging stopped, screen remains active` | Failure is screen-only after sink failure; successful close DEBUG is also screen-only. [source](../source/event_log.c) |
| E44 | `DEBUG` | log file | `Closed successfully (%lu bytes)` | Failure is screen-only after sink failure; successful close DEBUG is also screen-only. [source](../source/event_log.c) |

Conditional transfer levels: successful listings are DEBUG, successful file
transfers INFO. Cancelled transfers (local/control closure/ABOR) are INFO and never
called complete. Failed transfer result 451 is ERROR, 426 is WARN, other refusals
are INFO. A separate filesystem-error event records the underlying I/O failure.
`kind` is Upload, Download or Listing; `bytes` is filesystem-written for uploads
and TCP-acknowledged for downloads. An unsuccessful transfer's count is not a
completion claim. Queue overflow is best-effort telemetry loss, not dropped file data.

An FTP connection message starts after the control connection is accepted (not on
each TCP SYN). Login success/failure then records its outcome, without username,
or password. Accepted connections include the peer IPv4 address. IDs increase across slot reuse and reconnects in one boot.
File paths are validated virtual paths within the FTP root; they are never raw
commands/PASS arguments. Addresses and paths/filenames can be private, so sanitize them when
sharing logs. Starts occur after file open/temp creation. Completion occurs only
after download ACK/close or upload sync/close/publication and data close.

The event producer only copies metadata into a fixed 64-record queue. The
application pump drains at most eight records per call; shutdown drains the tail.
No event formatting, SD I/O or heap allocation occurs in network callbacks.
Overflow preserves queued records, increments a 64-bit omitted count and emits a
WARN when the consumer observes it. It cannot block or alter transfer success.

### Direct logger markers and destination exceptions

| Level | Exact marker/template | Destination / trigger |
| --- | --- | --- |
| ERROR | `logger: formatter unavailable` | Direct fallback on formatter creation/format/flush failure; screen and usable file sink. |
| WARN | `logger: Diagnostic file output truncated (queue full)` | File-only, at most once per snapshot if marker fits; remainder omitted from file. Direct queue marker, no extra severity-filter check. |
| Original level | ` [display truncated]` | Inline screen-only suffix for a record larger than the entire display ring; file retains full entry if sink healthy. |

Log-sink failure operation strings are `create`, `write`, `sync`, `close`,
`file queue backpressure`, `FAT file-size limit`, `rotation`, `header`. Results are filesystem codes or
-1 short write, -2 FAT size limit, -3 queue backpressure failure, -4 invalid/short ownership header.
A FIFO that remains full for five seconds during a long storage operation now
reports the existing queue-backpressure error and disables the file sink instead
of panicking; in-flight ownership is retained. Failure records
are screen-only because the sink has failed. Close success, UNMOUNT and POWER OFF
occur after file close and cannot be recorded in that file. Early records reach
the file only if retained and admitted when configured logging starts.

## State names

All become `state: <name> (result <number>)`. Result is normally zero, but can be
an error code; RECONNECT CONFIG still uses it for a retry count, at DEBUG.
The bottom-screen stage remains visible even when its chronological record is
filtered. Application names appear once below even if called at multiple sites.

| ID | State name | Level | Source / qualification |
| --- | --- | --- | --- |
| S01 | `SEEKING NETWORK` | DEBUG | [source](../source/arm11/main.c) |
| S02 | `RADIO RESTART WAIT` | DEBUG | [source](../source/arm11/main.c) |
| S04 | `RADIO RESCAN` | DEBUG | [source](../source/arm11/app_radio.c) |
| S05 | `RECONNECT CONFIG` | DEBUG | [source](../source/arm11/main.c) |
| S06 | `AUTH / DEVICE ENTROPY` | DEBUG | [source](../source/arm11/app_network.c) |
| S07 | `PXI` | DEBUG | [source](../source/arm11/main.c) |
| S08 | `SD MOUNT` | DEBUG | [source](../source/arm11/main.c) |
| S08a | `SD SPACE` | DEBUG | Startup cached capacity lookup for the graphical status header. [source](../source/arm11/main.c) |
| S09 | `CONFIG READ` | DEBUG | [source](../source/arm11/main.c) |
| S10 | `EXPORT ROOT` | DEBUG | [source](../source/arm11/main.c) |
| S11 | `FTP CONFIG / ROOT` | DEBUG | [source](../source/arm11/main.c) |
| S13 | `FW SOURCE` | DEBUG | [source](../source/arm11/main.c) |
| S14 | `SD ROOT STATUS` | DEBUG | [source](../source/arm11/main.c) |
| S15 | `DISPLAY OK` | DEBUG | [source](../source/arm11/main.c) |
| S16 | `UNMOUNT` | DEBUG | [source](../source/arm11/main.c) |
| S17 | `POWER OFF` | DEBUG | [source](../source/arm11/main.c) |
| S18 | `FAIL RECONNECT CONFIG` | ERROR | [source](../source/arm11/main.c) |
| S19 | `FAIL RECONNECT ROOT` | ERROR | [source](../source/arm11/main.c) |
| S19a | `FAIL RECONNECT STORAGE` | ERROR | Reconnect attempted while FTP or logger storage remains owned (result 206); no config read. [source](../source/arm11/main.c) |
| S20 | `FAIL SD MOUNT` | ERROR | [source](../source/arm11/main.c) |
| S21 | `FAIL CONFIG READ` | ERROR | [source](../source/arm11/main.c) |
| S22 | `FAIL CONFIG` | ERROR | [source](../source/arm11/main.c) |
| S23 | `FAIL EXPORT ROOT` | ERROR | [source](../source/arm11/main.c) |
| S24 | `FAIL FTP CONFIG / ROOT` | ERROR | [source](../source/arm11/main.c) |
| S26 | `FAIL SD ROOT STATUS` | ERROR | [source](../source/arm11/main.c) |
| S27 | `FAIL RECONNECT INPUT` | ERROR | [source](../source/arm11/main.c) |
| S28 | `FAIL AUTH INPUT` | ERROR | [source](../source/arm11/main.c) |
| S29 | `FAIL FW LOAD` | ERROR | [source](../source/arm11/main.c) |
| S30 | `SERVICE STOPPED` | DEBUG | [source](../source/arm11/main.c) |
| S31 | `RADIO SAFE STOP` | ERROR | [source](../source/arm11/main.c) |
| S34 | `RADIO SAFE STOP` | ERROR | [source](../source/arm11/main.c) |
| S37 | `NETWORK SAFE STOP` | ERROR | [source](../source/arm11/main.c) |
| S38 | `TCP CHECK PASSED` | DEBUG | [source](../source/arm11/main.c) |
| S39 | `RADIO HOST` | DEBUG |  [names](../source/sdio/sdio.c) |
| S40 | `RADIO RESET` | DEBUG |  [names](../source/sdio/sdio.c) |
| S41 | `SDIO CMD0` | DEBUG |  [names](../source/sdio/sdio.c) |
| S42 | `SDIO OCR` | DEBUG |  [names](../source/sdio/sdio.c) |
| S43 | `SDIO RCA` | DEBUG |  [names](../source/sdio/sdio.c) |
| S44 | `SDIO SELECT` | DEBUG |  [names](../source/sdio/sdio.c) |
| S45 | `SDIO CCCR` | DEBUG |  [names](../source/sdio/sdio.c) |
| S46 | `SDIO CIS` | DEBUG |  [names](../source/sdio/sdio.c) |
| S47 | `SDIO FBR` | DEBUG |  [names](../source/sdio/sdio.c) |
| S48 | `SDIO FUNCTION` | DEBUG |  [names](../source/sdio/sdio.c) |
| S49 | `RADIO CHIP ID` | DEBUG |  [names](../source/sdio/sdio.c) |
| S50 | `RADIO ID OK` | DEBUG | Can repeat after identification, clock setup and width setup. [names](../source/sdio/sdio.c) |
| S51 | `SDIO DATA CLOCK` | DEBUG |  [names](../source/sdio/sdio.c) |
| S52 | `SDIO 4-BIT` | DEBUG |  [names](../source/sdio/sdio.c) |
| S53 | `FW VALIDATE` | DEBUG |  [names](../source/radio/radio.c) |
| S54 | `COLD STATE` | DEBUG |  [names](../source/radio/radio.c) |
| S55 | `BMI TARGET INFO` | DEBUG |  [names](../source/radio/radio.c) |
| S56 | `RADIO CLOCKS` | DEBUG |  [names](../source/radio/radio.c) |
| S57 | `HELPER LOAD` | DEBUG |  [names](../source/radio/radio.c) |
| S58 | `HELPER EXECUTE` | DEBUG |  [names](../source/radio/radio.c) |
| S59 | `MAIN FW LOAD` | DEBUG |  [names](../source/radio/radio.c) |
| S60 | `DATASET LOAD` | DEBUG |  [names](../source/radio/radio.c) |
| S61 | `BMI HANDOFF` | DEBUG |  [names](../source/radio/radio.c) |
| S62 | `BOARD READY` | DEBUG |  [names](../source/radio/radio.c) |
| S63 | `HTC READY WAIT` | DEBUG |  [names](../source/radio/radio.c) |
| S64 | `HTC CONNECT` | DEBUG |  [names](../source/radio/radio.c) |
| S65 | `HTC SETUP` | DEBUG |  [names](../source/radio/radio.c) |
| S66 | `WMI READY WAIT` | DEBUG |  [names](../source/radio/radio.c) |
| S67 | `CHANNEL QUERY` | DEBUG |  [names](../source/radio/radio.c) |
| S68 | `SCAN` | DEBUG |  [names](../source/radio/radio.c) |
| S69 | `SCAN COMPLETE` | DEBUG |  [names](../source/radio/radio.c) |
| S70 | `AP SELECT` | DEBUG |  [names](../source/security/wifi_session.c) |
| S71 | `ASSOC CONFIG` | DEBUG |  [names](../source/security/wifi_session.c) |
| S72 | `ASSOC WAIT` | DEBUG |  [names](../source/security/wifi_session.c) |
| S73 | `EAPOL WAIT` | DEBUG |  [names](../source/security/wifi_session.c) |
| S74 | `EAPOL OBSERVED` | DEBUG |  [names](../source/security/wifi_session.c) |
| S75 | `DISCONNECT` | DEBUG | Successful finite diagnostic completion; not normal FTP teardown. [names](../source/security/wifi_session.c) |
| S76 | `EAPOL M2 TX` | DEBUG |  [names](../source/security/wifi_session.c) |
| S77 | `EAPOL M3 WAIT` | DEBUG |  [names](../source/security/wifi_session.c) |
| S78 | `WPA KEYS VERIFIED` | DEBUG |  [names](../source/security/wifi_session.c) |
| S79 | `EAPOL M4 TX` | DEBUG | Defined legacy name; no current emitter. [names](../source/security/wifi_session.c) |
| S80 | `KEY INSTALL` | DEBUG | Defined legacy name; no current emitter. [names](../source/security/wifi_session.c) |
| S81 | `DHCP WAIT` | DEBUG |  [names](../source/security/wifi_session.c) |
| S82 | `DHCP BOUND` | DEBUG |  [names](../source/security/wifi_session.c) |
| S83 | `TCP CLIENT WAIT` | DEBUG | Memory diagnostic only. [names](../source/security/wifi_session.c) |
| S84 | `TCP STREAM RUN` | DEBUG | Memory diagnostic only. [names](../source/security/wifi_session.c) |
| S85 | `TCP STREAM DONE` | DEBUG | Memory diagnostic only. [names](../source/security/wifi_session.c) |
| S86 | `GROUP KEY UPDATE` | DEBUG | Routine rekey/auth action servicing, DEBUG only. [names](../source/security/wifi_session.c) |
| S87 | `FTP SERVING` | DEBUG | DEBUG on each callback; separate INFO ready message only for a new serving attempt. [names](../source/security/wifi_session.c) |

Defensive enum fallbacks `UNKNOWN_STAGE` / `UNKNOWN` are also DEBUG. `BOOT` and
`DISPLAY INIT` initialize the last-stage variable but do not emit stage records.
Special negative-test PASS/FAIL states are not ordinary FTP service events.

## Full snapshot fields

Every row below is DEBUG, component `details`. Emitted at DEBUG exit or forced
manual diagnostics only, never periodically. Each newline-delimited format is listed separately.
Repeated rows: one per SDIO function (max 7), verified blob (max 4), configured
endpoint, reported channel, retained sanitized AP, or completed recent attempt
(max 16; three rows per attempt). Nonce/key fields are flags/masks/counters, not
nonce/key bytes. AP rows omit SSID/BSSID. No passwords, PSKs, MACs or IPs occur in
these snapshot formats. BEGIN/END markers and INFO totals appear above.

| ID | Level | Exact template after `details:` | Source |
| --- | --- | --- | --- |
| D01 | DEBUG | `Diagnostic counters at this checkpoint` | [source](../source/arm11/app_diagnostics.c) |
| D02 | DEBUG | `build=%s` | [source](../source/arm11/app_diagnostics.c) |
| D03 | DEBUG | `model=%s` | [source](../source/arm11/app_diagnostics.c) |
| D04 | DEBUG | `network=%s` | [source](../source/arm11/app_diagnostics.c) |
| D05 | DEBUG | `authentication=SEE_COUNTERS` | [source](../source/arm11/app_diagnostics.c) |
| D06 | DEBUG | `ip=SEE_COUNTERS` | [source](../source/arm11/app_diagnostics.c) |
| D07 | DEBUG | `ftp_writes=SEE_COUNTERS` | [source](../source/arm11/app_diagnostics.c) |
| D08 | DEBUG | `firmware_profile=ar6014-nwm-11264` | [source](../source/arm11/app_diagnostics.c) |
| D09 | DEBUG | `config_read_ok=%u export_root_ok_after=%u` | [source](../source/arm11/app_diagnostics.c) |
| D10 | DEBUG | `input_edges=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D11 | DEBUG | `radio_error=%u %s stage=%u %s elapsed_ticks=%lu quiesced=%u` | [source](../source/arm11/app_diagnostics.c) |
| D12 | DEBUG | `controller_revision=%04x ports=%04x ocr=%08lx rca=%04x` | [source](../source/arm11/app_diagnostics.c) |
| D13 | DEBUG | `cccr=%02x sd_revision=%02x caps=%02x functions=%u io_enable=%02x io_ready=%02x irq_enable=%02x bus=%02x` | [source](../source/arm11/app_diagnostics.c) |
| D14 | DEBUG | `vendor=%04x device=%04x identity_valid=%u common_cis=%06lx f0_max_block=%u` | [source](../source/arm11/app_diagnostics.c) |
| D15 | DEBUG | `chip_id=%08lx chip_id_valid=%u` | [source](../source/arm11/app_diagnostics.c) |
| D16 | DEBUG | `commands=%lu cmd52_read_bytes=%lu cmd52_write_bytes=%lu pio_read_bytes=%lu pio_write_bytes=%lu data_commands_ok=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D17 | DEBUG | `last_command=%04x arg=%08lx response=%08lx status=%08lx error_status=%08lx` | [source](../source/arm11/app_diagnostics.c) |
| D18 | DEBUG | `sdio_cis_speed=%02x cis_max_hz=%lu data_clock_hz=%lu data_clock_reg=%04x data_clock_verified=%u bus_width=%u` | [source](../source/arm11/app_diagnostics.c) |
| D19 | DEBUG | `sdio_width_attempted=%u width_verified=%u bus_before=%02x bus_after=%02x caps_before=%02x caps_after=%02x host_option=%04x` | [source](../source/arm11/app_diagnostics.c) |
| D20 | DEBUG | `cis_headers=%u last_address=%06lx id=%02x length=%02x id_valid=%u length_valid=%u` | [source](../source/arm11/app_diagnostics.c) |
| D21 | DEBUG | `cis_empty_tuples=%u first_empty_address=%06lx first_empty_id=%02x` | [source](../source/arm11/app_diagnostics.c) |
| D22 | DEBUG | `function=%u interface=%02x extended=%02x cis=%06lx block_size=%u` | [source](../source/arm11/app_diagnostics.c) |
| D23 | DEBUG | `bootstrap_attempted=%u firmware_io=%lu failed_blob=%u ssid_configured=%u` | [source](../source/arm11/app_diagnostics.c) |
| D24 | DEBUG | `bootstrap_error=%u %s stage=%u %s elapsed_ticks=%lu ticks_per_ms=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D25 | DEBUG | `verified_blobs=%u expanded_bytes=%lu uploaded_payload_bytes=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D26 | DEBUG | `bmi_version=%08lx type=%lu commands=%lu last_cmd=%lu helper_result=%08lx` | [source](../source/arm11/app_diagnostics.c) |
| D27 | DEBUG | `board_before=%lu board_after=%lu board_pointer=%08lx` | [source](../source/arm11/app_diagnostics.c) |
| D28 | DEBUG | `htc_ready=%u wmi_ready=%u wmi_version=%08lx version12=%u version14=%u phy=%u` | [source](../source/arm11/app_diagnostics.c) |
| D29 | DEBUG | `credit_total=%u available=%u size=%u returned=%lu control_ep=%u max_eps=%u` | [source](../source/arm11/app_diagnostics.c) |
| D30 | DEBUG | `rx_packets=%lu tx_packets=%lu unknown_events=%lu last_event=%04x length=%u` | [source](../source/arm11/app_diagnostics.c) |
| D31 | DEBUG | `host_status=%02x cpu_status=%02x error_status=%02x count_status=%02x lookahead_valid=%02x` | [source](../source/arm11/app_diagnostics.c) |
| D32 | DEBUG | `scan_done=%u status=%lu channels=%u ap_count=%u target_count=%u bss_events=%u overflow=%u rejected_bss=%lu` | Per-scan rejected BSS count; no per-beacon message. [source](../source/arm11/app_diagnostics.c) |
| D33 | DEBUG | `htc_check=%u %s lookahead=%08lx header_valid=%u header=%08lx control0=%02x control1=%02x` | [source](../source/arm11/app_diagnostics.c) |
| D34 | DEBUG | `htc_payload_bytes=%u control_valid=%u control_id=%04x ready_valid=%u ready_credits=%u ready_credit_size=%u ready_endpoints=%u` | [source](../source/arm11/app_diagnostics.c) |
| D35 | DEBUG | `htc_service_valid=%u service_id=%04x status=%u endpoint=%u maximum=%u` | [source](../source/arm11/app_diagnostics.c) |
| D36 | DEBUG | `channel_check=%u %s header_valid=%u byte0=%02x count=%u payload_bytes=%u expected_bytes=%u` | [source](../source/arm11/app_diagnostics.c) |
| D37 | DEBUG | `channel_entry_valid=%u index=%u frequency=%u` | [source](../source/arm11/app_diagnostics.c) |
| D38 | DEBUG | `wmi_command_error_valid=%u command=%04x code=%u` | [source](../source/arm11/app_diagnostics.c) |
| D39 | DEBUG | `firmware=%s bytes=%lu sha256=%s` | [source](../source/arm11/app_diagnostics.c) |
| D40 | DEBUG | `endpoint=%u service=%04x maximum=%u debt=%u` | [source](../source/arm11/app_diagnostics.c) |
| D41 | DEBUG | `channel_index=%u mhz=%u` | [source](../source/arm11/app_diagnostics.c) |
| D42 | DEBUG | `ap_index=%u mhz=%u rssi=%d privacy_rsn_bits=%u target_match=%u` | [source](../source/arm11/app_diagnostics.c) |
| D45 | DEBUG | `connection_attempted=%u error=%u %s stage=%u %s elapsed_ticks=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D46 | DEBUG | `wifi_profile=nwm-host-auth1-configured-cipher-match8-directed` | [source](../source/arm11/app_diagnostics.c) |
| D47 | DEBUG | `mac_seen=%u profile_known=%u selected=%u mhz=%u rssi=%d rsn_caps=%04x compatible=%u` | [source](../source/arm11/app_diagnostics.c) |
| D48 | DEBUG | `bss_matches=%lu eligible_events=%lu malformed_rsn=%lu unsupported_security=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D49 | DEBUG | `associated=%u eapol_m1=%u disconnect_submitted=%u control_frames=%lu data_frames=%lu ignored_data=%lu eapol_frames=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D50 | DEBUG | `wifi_last_command=%04x bytes=%u last_event=%04x bytes=%u transport_error=%u` | [source](../source/arm11/app_diagnostics.c) |
| D51 | DEBUG | `command_error_valid=%u id=%04x code=%u disconnect_valid=%u reason=%u status=%u bytes=%u` | [source](../source/arm11/app_diagnostics.c) |
| D52 | DEBUG | `disconnect_full=%u declared_assoc_bytes=%u available_tail_bytes=%u` | [source](../source/arm11/app_diagnostics.c) |
| D53 | DEBUG | `assoc_bytes=%u beacon_ie_bytes=%u request_bytes=%u response_bytes=%u` | [source](../source/arm11/app_diagnostics.c) |
| D54 | DEBUG | `data_ep=%u info=%02x bytes=%u ethertype=%04x eapol_version=%u descriptor=%u key_info=%04x key_length=%u key_data_bytes=%u` | [source](../source/arm11/app_diagnostics.c) |
| D55 | DEBUG | `data_check=%u %s length_present=%u declared=%u available=%u llc_snap=%u snap_valid=%u snap_type=%04x padding=%u` | [source](../source/arm11/app_diagnostics.c) |
| D56 | DEBUG | `padded_frames=%lu padding_bytes=%lu padded_arp_frames=%lu padded_ip_frames=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D57 | DEBUG | `unsupported_llc=%lu unsupported_oui=%lu ignored_check=%u ignored_declared=%u ignored_available=%u ignored_llc_snap=%u ignored_padding=%u` | [source](../source/arm11/app_diagnostics.c) |
| D58 | DEBUG | `rx_polls=%lu rx_poll_ticks=%lu rx_poll_max_ticks=%lu rx_poll_timeouts=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D59 | DEBUG | `device_nonce=%u entropy_error=%u %s entropy_words=%lu entropy_ticks=%lu plaintext_config=%u` | [source](../source/arm11/app_diagnostics.c) |
| D60 | DEBUG | `credential_error=%u %s filesystem_error=%lu passphrase_derived=%u` | [source](../source/arm11/app_diagnostics.c) |
| D61 | DEBUG | `supplicant=hostap-4c3c58ba96d2 state=%d error=%u %s completed=%u ignored_eapol=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D62 | DEBUG | `auth_heap_used=%lu auth_heap_high=%lu queued_keys=%lu queued_tx=%lu m2_submitted=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D63 | DEBUG | `eapol_tx_frames=%lu eapol_tx_body_bytes=%lu group_key_submitted=%lu group_reply_submitted=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D64 | DEBUG | `group_updates=%lu last_ticks=%lu max_ticks=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D65 | DEBUG | `keys_ready=%u key_mask=%u m4_submitted=%lu keys_submitted=%lu sync_submitted=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D66 | DEBUG | `ip_started=%u dhcp_lease=%u dhcp_state=%u dhcp_before_stop=%u dhcp_states_seen=%04x ip_stopped=%u address_cleared=%u` | [source](../source/arm11/app_diagnostics.c) |
| D67 | DEBUG | `ip_rx_frames=%lu rx_bytes=%lu rx_dropped=%lu tx_queued=%lu tx_submitted=%lu tx_bytes=%lu tx_discarded=%lu tx_full=%lu tx_depth=%u tx_high=%u idle_arp_queued=%lu idle_arp_failed=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D68 | DEBUG | `arp_received=%lu icmp_received=%lu udp_received=%lu mem_used=%lu mem_high=%lu pbuf_used=%lu pbuf_high=%lu udp_used=%lu timeouts_used=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D69 | DEBUG | `ftp_sessions=%lu logins=%lu login_failures=%lu commands=%lu malformed=%lu transfers=%lu aborts=%lu fs_errors=%lu stopped=%u` | [source](../source/arm11/app_diagnostics.c) |
| D70 | DEBUG | `ftp_read=%llu queued=%llu acked=%llu max_fs_ms=%lu skipped_entries=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D71 | DEBUG | `ftp_writes_configured=%u unlocked=%u uploads=%lu received=%llu written=%llu synced=%llu retained_temps=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D72 | DEBUG | `attempts=%llu recent=%u rescans=%llu restarts=%llu input_error=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D73 | DEBUG | `attempt_resource_highwater_scope=boot; ring/fs=attempt recovery_data_discarded=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D74 | DEBUG | `attempt_timing=%llu kind=%u started_ms=%llu ended_ms=%llu ready_ms=%llu wait_ms=%lu elapsed_ms=%llu` | [source](../source/arm11/app_diagnostics.c) |
| D75 | DEBUG | `attempt=%llu radio=%u boot=%u session=%u served=%u clean=%u uploads=%lu written=%llu acked=%llu io_errors=%lu retained_temps=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D76 | DEBUG | `attempt_resources=%llu mem_high=%lu pbuf_high=%lu tcp_high=%lu segments_high=%lu auth_high=%lu rx_ring_high=%lu fs_max_ms=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D77 | DEBUG | `ftp_rx_buffer_high=%lu rx_refused=%lu rx_retries=%lu write_jobs=%lu write_ms=%llu` | [source](../source/arm11/app_diagnostics.c) |
| D78 | DEBUG | `tcp_started=%u accepted=%u error=%u %s peer_fin=%u closing=%u done=%u stopped=%u secret_cleared=%u elapsed_ms=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D79 | DEBUG | `stream_error=%u %s blocks=%lu bytes=%lu elapsed_ms=%lu minimum_ms=%lu done=%u` | [source](../source/arm11/app_diagnostics.c) |
| D80 | DEBUG | `tcp_received=%lu consumed=%lu queued=%lu acked=%lu refused=%lu busy=%lu pending=%u pending_high=%u` | [source](../source/arm11/app_diagnostics.c) |
| D81 | DEBUG | `tcp_rx_segments=%lu pcbs_used=%lu pcbs_high=%lu listeners=%lu segments_used=%lu segments_high=%lu` | [source](../source/arm11/app_diagnostics.c) |
| D82 | DEBUG | `stream_sha256=%s` | [source](../source/arm11/app_diagnostics.c) |

## Display output outside the logger

These have **no severity**, bypass `log_level`, and do not go to the event file.

| Surface | Contents / timing |
| --- | --- |
| Top header | Level, File log on/off/FAILED/closed, history/live, navigation help. Viewer redraw is not a new event. |
| Bottom startup | Build/model, mode, root/write/IP status and controls. |
| Bottom progress | Stage and numeric result, independent of the chronological filter. |
| Bottom dashboard | Uptime/heartbeat/keys, IP/port, root/write status, session capacity and transfer counters; overwritten every 250 ms. Memory mode shows stream progress instead. |
| Bottom retry | Disconnected, offline/recovery pending and writes locked. |
| Bottom service-end report | SD/root checks, radio/chip/stage/security/transport counters, selected frequency, firmware I/O, authentication/IPv4 or frame checks, GTK counters and closed lease. `Compatible` is the AP/security compatibility flag; `Auth` is the authentication result. The displayed IP is private. |
| Fatal stop | FAIL STOP, build/stage/reason and photograph instruction; terminal, no recursive SD logging. |
| Debug heap guards | Invalid heap pointer, corrupted metadata/size, heap underflow/overflow, or backing outside reserved FCRAM. Uses the panic path below; no event level/file record. See [heap guards](../source/arm11/heap_guard.c). |
| libn3ds panic/assert/exception | CPU/type, build/stage, assertion/message, registers/stack, ARM9 cleanup and power controls. Separate sensitive dump, no event level or file record. |

Sources: [main](../source/arm11/main.c), [viewer](../source/arm11/log_native.c),
[platform fault](../source/platform.c), [exception patch](../patches/libn3ds-platform.patch).
Upstream wpa_supplicant stdout debug is disabled; lwIP platform diagnostics are
no-ops. Those upstream strings are not extra log producers in this build.

## Expected test warnings and remaining verbosity

The older `tools/ftp_client.py` workflow deliberately sends `NOOP\x00`. One malformed-command warning and
FTP 500 rejection are expected; it then verifies a new connection. It also tests
cancelled transfers and refusals, which now have per-session outcomes. These are
activity-driven, not periodic diagnostics. Twenty-four client connect/disconnect
cycles intentionally generate many INFO session records during the test.

Each unsuccessful scan still produces a user-facing scan and unavailable/retry
message. There is no periodic idle or rekey chatter. A full explicit snapshot is
still large by design and bypasses the filter only for that request. Retained
snapshot formatting-warning code is unreachable while append_log returns true;
actual formatter failures use the logger ERROR fallback.

SOURCE_REVIEWED: every project event producer, direct marker, stage table/call and
snapshot literal was inspected. Host tests cover severity/filter behavior, quiet
rekey callbacks, cancellation, session IDs, bounded queue overflow, secret-free
session events and completion ordering. Native log generation and shutdown have
scoped evidence in [release results](RELEASE.md#supported-configurations); this is not
a claim that every listed message or screen rendering has been exercised.


## Socket lifecycle details

The socket template is `Client %llu %s (port %u; result %d; state %u)`.
Details are `passive listening`, `data connected`, `data locally aborted`, and
`control peer closed` at DEBUG; `data rejected`, `data error`, and `control error`
at WARN. TCP callbacks only enqueue metadata. A result is a lwIP error (e.g. -14
means reset, -13 abort, -15 closed), except positive data-rejection reasons:
1 missing control socket, 2 existing data socket, 3 missing passive authorization,
4 peer address mismatch. State numbers follow `FtpState` in `include/ftp.h`.
No packets, credentials, commands or TCP sequence numbers are logged.

Service-ready INFO now includes the acquired IPv4 and FTP port; client-connected
INFO includes the accepted control peer IPv4. These are deliberately local-log
fields; sanitize addresses along with private paths before exporting evidence.

## SD sharing message

| Level | Message | Trigger |
| --- | --- | --- |
| INFO | `FTP: Export directory: sd:/` | After valid startup configuration. |

Whole-SD sharing is unconditional. No sensitive-root warning is emitted.

## Rotation failure reporting

Rotation adds no routine console messages. It uses the existing ERROR template
`log file: <operation> failed (result <code>); SD logging stopped, screen remains active`.
Operations include `rotation`, `create`, `header`, `write`, `sync` and `close`.
Positive results are libn3ds `Result` values: 8 through 26 are FatFs errors
plus 7, so 8 is a disk I/O error, meaning the SD controller reported a failed
command.
Native result -4 means an unrecognized/short ownership header or invalid probe
result; preserve that file. File metadata (`# firmftp log v1`, build line) is not
a severity-filtered log event. Successful final close remains DEBUG and reports
bytes in the final active file. Size/count/boot behavior is in [Logging](LOGGING.md).

File management adds one INFO event after successful metadata completion:
`Client <id> created directory|removed directory|deleted file|renamed to|set modification time: <path>`.
The path for rename is the destination. Expected busy/denied replies are not ERROR
logs; unexpected filesystem failures retain the existing storage ERROR event.

Client compatibility adds DEBUG snapshot field `ftp_resume_prefix_copied` (bytes
written while copying an existing upload prefix). No periodic log lines are added.

### NAND/SD firmware source

| Level | Message | When |
| --- | --- | --- |
| INFO | `Loaded Wi-Fi firmware from NAND (NWM v...)` | NWM extraction and integrity checks succeeded |
| INFO | `Loaded Wi-Fi firmware from SD override` | All four explicitly supplied SD files loaded |
| DEBUG | `NAND firmware: applied ... key database entries; other slots retain boot keys` | Count only; never key bytes or fingerprints |
| ERROR | `Firmware loading failed: ... (result ...)` | Filesystem, key database, integrity, layout, crypto or allocation error |

`FW SOURCE` starts source selection; `FW SD LOAD` is the SD loader progress
message (from `radio_firmware.c`). `FW CANCELLED` is a DEBUG application stage
for local cancellation. Loader progress stages (`FW NAND OPEN`, `FW NAND READ`, `FW CONTENT CHECK`,
`FW NCCH DECRYPT`, `FW CODE UNPACK`, `FW TYPE4 EXTRACT`) use the existing DEBUG
stage log. Cancellation is not logged as a firmware error. Differing reference
blob hashes retain the single WARN documented above.

## Saved system networks

Source `network`, emitted by [application network preparation](../source/arm11/app_network.c);
normal per-output filters apply. SSIDs, BSSIDs, PMKs, passphrases
and raw save contents are never included.

| Level | Template | Frequency |
| --- | --- | --- |
| INFO | `Loaded %u saved network(s) from NAND` | Successful cache load; clean radio restarts reuse the cache |
| WARN | `Skipped %u unsupported or invalid saved network record(s)` | When a successful load skipped records |
| INFO | `Connecting using saved network slot %u (%s)` | Selected slot and DHCP/static mode after each successful scan |
| DEBUG | `Saved scan result=%s selected_slot=%u selected_record=%u` | Once after each saved-network scan, including unsuccessful/partial scans, before credentials or failure history change; slot 0 means no candidate |
| DEBUG | `Saved candidate slot=%u record=%u security=%s failure_rank=%u eligible=%lu peak_rssi=%d selected=%u` | At most six rows per scan; eligible counts only validated compatible observations, peak is their strongest RSSI, and RSSI is meaningless when eligible=0. Failure rank 0 means unfailed; positive ranks retry oldest first |
| ERROR | `System network loading failed (result %lu); configure an explicit SSID to override` | Terminal input failure |

`SYSTEM NETWORKS` is a DEBUG stage; `FAIL SYSTEM NETWORKS` preserves the numeric
error on screen. A saved-profile scan with no compatible AP follows the existing
recoverable AP-not-found path.

### Explicit legacy Wi-Fi modes

| Message | Level | Trigger |
| --- | --- | --- |
| `network: Connecting with WPA2/AES`, `WPA1/TKIP`, `WPA1/AES`, `WPA2/TKIP`, `WEP`, or `Open` | INFO | [Radio orchestrator](../source/arm11/app_radio.c), each initialized connection attempt; no SSID/key |
| `network: TKIP integrity failure; disconnected for 60 seconds before retrying` | WARN | Valid firmware MIC-error event and recoverable teardown |

Developer stage names now use `AP SELECT` and `WPA KEYS VERIFIED` for both WPA
versions. The legacy no-compatible-AP enum retains its numeric value; its readable
error is now `NO_COMPATIBLE_AP`. WEP and saved Open profiles bypass the WPA/EAPOL stages.


### Target statistics

DEBUG snapshots/exit diagnostics include `target_stats` (enabled, pending,
disabled, requests, reports, timeouts, consecutive misses, late reports, send
failures, invalid reports, command
errors/code, report bytes and last report time) and `target_tx_packets` /
`target_rx_packets` with failures, retries, CRC errors, key misses and decryption
errors. These are saturating totals per connection attempt from the target's
interval reports. Zero reports means unavailable telemetry, not zero radio errors.
Five-second sampling on the known NWM profile updates RAM without periodic log output. INFO and
normal display responsiveness are unchanged. `wifi_profile` now says
`configured-cipher` instead of incorrectly labeling every mode `cipher4`.

Target statistics DEBUG snapshots also report `beacon_rssi` (raw last report),
`signal_valid`, `signal_dbm` and `signal_ms` (last accepted sample time). These
fields diagnose gray UI bars and stale samples; they emit no periodic INFO logs.

## Known diagnostic-label limitations

Debug builds add `radio trace` at DEBUG, emitted by
`source/radio/radio_trace_log.c` within detailed diagnostics:

| Template family | Meaning |
| --- | --- |
| `v1 frozen=... records=... overwritten=... ordinary_tx=... stream_timeouts=... malformed_timeouts=... observed_streams=... last_tx_begin=... last_tx_end=...` | Retention, traffic/timeout counts and latest recorded control/auth submission sequence |
| `status_valid=... +... ms status=... lookahead_valid=... pending=... reads=... rx=+... ms cached=... header=... cached_reads=... mailbox=... padded=... completed=...` | Last actual target status, lookahead provenance and mailbox progress |
| `boundary/record #... +... ms gen=... phase=... <kind> id=... bytes=... ep=... result=... value=... credit=... debt=.../...` | Reconnect boundary or chronological metadata record |

The [radio guide](RADIO.md#diagnostic-transport-recorder) defines all fields and
limits. Recorded terminal failure also triggers existing detailed diagnostics
with reason `radio failure`, without overriding filters. This is not periodic
output. Release has neither the new messages nor the recorder storage. Existing
DEBUG counters and manual-snapshot semantics are unchanged.

### Service and credential labels

The DEBUG snapshot's `network` field is `FTP` or `TCP_MEMORY`, independent of Wi-Fi
security. The removed negative-test and stored-nonce-slot fields are no longer
emitted; audit IDs are not renumbered. Device-entropy counters remain available.
The service-end screen uses `Compatible` for AP/security compatibility and
`Auth` for the authentication result, covering WPA/WPA2, WEP and Open. Neither
field identifies a protocol or cipher. The INFO `Connecting with ...` event
reports the configured security mode.

The input adapter emits `Touch unavailable; use buttons` at WARN once when touch
initialization fails or the active SPI input path fails. This does not stop FTP.
The dashboard diagnostic button has a five-second cooldown; its snapshot reason is
`Local controls`. Interface redraws do not generate routine log events.

Successful startup emits one DEBUG `boot` summary after configuration:
`Startup ms: display_ipc=%lu mount=%lu space=%lu config=%lu root=%lu logging=%lu`.
Each duration comes from independent monotonic timer reads around the named
phase; early measurements are retained until the INI establishes sink filters.
The space phase reads cached geometry/counts only; it does not wait for the
incremental ARM9 FAT scan. No routine INFO message is added.

## Settings and brightness

| Level | Source | Message / trigger |
| --- | --- | --- |
| WARN | `display` | `LCD calibration unavailable; brightness limited to 20-64` when neither NAND copy is usable |
| WARN | `power` | `Low battery during transfer. Connect the charger.` once during a transfer at 10% or below while not charging. Charging or a reading above 12% rearms it. |
| WARN | `power` | `Low-battery alarm unavailable; battery protection is limited` once at startup if the MCU interrupt mask could not be written. Only the check made when discharging begins can then lock writes. |
| WARN | `power` | `Battery low. File changes are locked until charging; active operations may finish` when the low-battery lock is applied (5% alarm, or discharging begins at 5% or below) |
| INFO | `power` | `Battery lock released; file changes are allowed` or `Battery lock released; choose Allow changes to resume` when charging starts or the option is saved off; the wording follows the protection setting |
| WARN | `power` | `Battery critical. Closing files and powering off` once at the 0% alarm, immediately before emergency cleanup; the final marker is E15a |
| INFO | `settings` | `Settings saved` after checked publication succeeds |
| ERROR | `settings` | `Save failed (result %lu)` after an accepted save fails |

Brightness/level previews and busy save attempts update the UI without logging.
All messages respect the currently previewed display/file thresholds. No
configuration text or calibration bytes enter these messages.

`FAIL TIMEZONE` uses the existing ERROR stage-failure formatter when a selected
embedded zoneinfo entry is invalid. It never falls back silently to a fixed offset.


## Manual time sync

Source `time`; messages occur once per requested operation or observed outcome.

| Level | Message | Meaning |
| --- | --- | --- |
| INFO | `Syncing clock using <service>` | Manual action accepted; names Cloudflare or NTP Pool. |
| INFO | `Clock synced to UTC` | RTC write and readback succeeded. |
| WARN | `Time server lookup failed` | DNS failed or returned an unusable address. |
| WARN | `Time service unavailable` | SNTP could not allocate its PCB. |
| WARN | `Time sync timed out; try again` | The 20-second operation deadline expired. |
| WARN | `Time server declined; try later` | Matching KoD; pause for an hour. |
| WARN | `Time is outside the clock range` | Rounded response exceeds RTC range. |
| ERROR | `Clock update failed` | RTC write or verification failed. |
| DEBUG | `Time sync cancelled` | Shutdown or address loss cancelled pending work. |

Malformed or unrelated packets are silently discarded; no packet/nonce details
are logged. NTP never changes monotonic log timestamps.

## Missing configuration

| Level | Component | Message / trigger |
| --- | --- | --- |
| INFO | `config` | `No settings file; using defaults` after startup uses the absent-file defaults. No credentials are logged. |

## Manual software updates

Source `update`; only state changes are emitted, with existing sink filters,
plus one DEBUG line per verified HTTPS connection.

| Level | Messages |
| --- | --- |
| INFO | `Checking for updates...`; `You have the latest version.`; `Version %s is available. Install this update?`; `Version %s is available. Loader SD path unavailable; install manually.`; `Downloading %s...`; `Installing update. Keep power connected.`; `Update installed. Power off, then launch firmftp again.`; `Update check cancelled`; `Update cancelled` |
| WARN | `Could not install (storage %lu). Keep any .update-tmp/.update-bak files for recovery.`; `Could not start HTTPS; sync the clock and retry`; `Storage is busy; try again when transfers finish`; `Could not start update download`; `Storage is busy; finish transfers and retry`; `Invalid update manifest`; `Downloaded FIRM failed verification` |
| WARN | HTTPS failures: `Update connection failed`; `Update request timed out`; `HTTPS verification failed; check clock`; `Update request failed`; `Update download was interrupted`; `No update manifest published yet`; `Invalid update server response`; `Too many update redirects`; `Update redirect refused` |
| DEBUG | `Secured with %s`: protocol version and cipher suite of each verified HTTPS connection, redirects included, such as `TLSv1.3 TLS1-3-CHACHA20-POLY1305-SHA256`. Public parameters only. |

`Verified update; waiting for storage...` is UI-only. HTTPS startup/allocation
failures are summarized by the controller's start-failure messages. No redirect
query tokens, certificates, payload bytes or credentials enter these logs.

### Runtime and live settings

- DEBUG **runtime** appears only in detailed debug-build snapshots. See
  [runtime measurements](LOGGING.md#runtime-measurements) for fields and units.
- INFO **FTP** reports whether a locally selected connection was disconnected
  or had already closed. It contains only the connection number.
- ERROR **settings** reports an unavailable saved timezone if the embedded
  lookup fails. The previous clock view stays active.
