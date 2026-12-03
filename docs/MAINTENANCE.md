# Maintenance work

This is the engineering follow-up list. Nothing here automatically schedules a hardware test or
changes the supported feature set. [Release limits](RELEASE.md#operational-limits)
separately describe unverified combinations and optional expansion.

## Filesystem latency

[Whole-file response budgets](STORAGE-TIMEOUTS.md) accommodate slow chain
traversal. Unusual directory/allocation scans and NAND OPEN's additional
initialization/key-file work remain unmeasured. An incremental FatFs rewrite or
cross-CPU progress protocol is not currently planned.

## Review coverage

The scoped review candidates below have host regressions. A combined release
smoke on New 3DS also confirmed cold launch with NAND firmware/saved networking,
DHCP, a hash-verified FTP download and logged clean service teardown. Homebrew
FTPd was reachable afterward. This does not exercise the injected failure cases
below or replace the separate maintainability and dependency follow-up work.
Reproduce new findings before changing behavior.

| Area | Investigation / desired coverage |
| --- | --- |
| FTP cancellation/completion | The listed cases now have host regressions: metadata/MFMT and management acceptance boundaries, staged/direct close failures during ABOR, control loss after storage completion but before 226 delivery, and resume offsets/seek failures/backpressure. Missing download-seek adapters now reject promptly. Preserve the distinction between storage completion and client receipt of its reply in future changes. |
| FTP resource pressure | Host regressions now cover retained control pbufs at a two-session limit, reset isolation/reuse, idle 421 under send backpressure, over-ACK cleanup, core close retries/timeouts and real lwIP deferred FIN allocation. Null-PCB accepts and unread-input FIN handling are also covered. These are focused ownership checks, not a maximum-session throughput claim. |
| Security framing/actions | Host regressions cover short/non-Key/oversized EAPOL during serving, subsequent GTK recovery, key callback validation/copy ownership, and per-callback timer gating. The session now delegates malformed EAPOL to the supplicant discard path, checks explicit active stages, and pauses due timers when an earlier callback queues native work. Native debug/release build checks do not establish new hardware coverage. |
| Native lifecycle | The native application host harness covers stop/shutdown precedence over unlock, reload refusal before config I/O while FTP/log storage is owned, totals across history eviction, and saved WPA2/WEP/Open credentials through scan selection, material, auth and erasure. Stop requests now suppress unlocks; reconnect checks storage ownership before reading the INI. Hardware boundaries are shimmed; this is not new hardware coverage. |
| Radio/NAND | Host regressions cover cancellation/I/O failure at all four HTC FBR accesses, profile-sized synthetic BMI uploads, multi-command mailbox RX/TX and partial failures, and SDIO faults at response/FIFO/data-end/BUSY waits. FBR cancellation now remains cancellation. Private ARM9 dispatch tests cover bounds, read/seek/short-I/O, key-file/device-init failures and close/unmount cleanup; AES hardware and successful physical NAND mounting remain outside these host checks. |
| Configuration/logging bounds | Host regressions cover all six saved records, maximum SSIDs, paired static addresses, all-zero WEP keys and invalid padding; native save-size limits, aligned allocation, short final reads and erasure; aggregate INI field limits and full-file bounds. Valid INI combinations fit the existing serialization buffers. Impossible log reservations now reject before eviction; existing whole-entry streaming/truncation and scrolling checks remain. All-zero WEP keys remain valid binary keys. |

Extend the existing actual-FatFs RAM-disk tests for storage policy and the IPC
dispatcher tests for command validation. Prefer regression coverage of the real
implementation over a parallel model.

## Maintainability work

Prioritize changes that make those tests easier to express, preserving tested
behavior in small steps:

1. Diagnostic formatting now lives in `source/arm11/app_diagnostics.c`, with a
   borrowed counter view supplied by `main.c` and host coverage of filtering,
   totals, history, failure cleanup and secret omission. Attempt timing, bounded
   history, completed totals and recovery bookkeeping now live in
   `source/arm11/app_lifecycle.c`, tested independently and through native capture
   callbacks. Private configuration/cache/material ownership, credential
   preparation and scan plans now live in `source/arm11/app_network.c`, with
   native handoff regressions. Configuration IPC and its storage gates stay in
   main. Radio/session orchestration now lives in `source/arm11/app_radio.c`,
   with scripted-boundary tests for rescan/restart, cancellation and cleanup.
   Main retains startup/UI, native storage gates and the outer SDIO quiesce gate.
   Disabled native bad-key/absent-AP artifacts and stored-nonce reservation
   paths have been removed. Wrong-key regressions use the normal session path;
   legacy auth-file validation and host migration tools remain compatible.
   Service-end labels now describe AP compatibility and authentication status
   without implying WPA2; the connection log names the configured security mode.
   Debug and release New 3DS XL cold-launch smokes passed NAND firmware/saved-WPA2
   loading, DHCP, short AP-outage recovery and hash-verified reads, with manual/exit
   diagnostics and clean teardown. Homebrew FTPd was reachable afterward.
   Builds and host checks pass; uploads, legacy security and visual confirmation
   of revised status labels were not retested.
2. The host-test command inventory now checks every C entry file and standalone
   build/run variant, with explicit Python helper exemptions and a read-only
   `--list` view. Compiler diagnostics, sanitizers and frame pointers now share
   one baseline while language modes and native exceptions remain explicit.
   FTP client entry points share hidden prompts and exclusive, private report
   reservations before network work, with synced results/checkpoints. Host tests
   cover collisions, symlinks, interruption, report I/O failures and bundled
   helper imports; protocol and unlock/recovery checks stay in their clients.
3. Shared IPC word helpers now derive descriptor/scalar offsets and counts from
   existing command encodings. FTP storage and NAND senders, validation and ARM9
   dispatch use them. Dispatch lives in owned `source/arm9/ipc_dispatch.c`; the
   donor entry point forwards to it without moving cache work or filesystem
   execution. Host wire-vector/cache-order tests supplement the native storage
   and loader checks. Debug/release New 3DS XL cold-launch smokes passed NAND
   firmware/saved-network loading and native FTP storage operations, with clean
   logged teardown and homebrew FTPd reachable afterward.
   The log adapter also uses the shared word helpers and named probe states;
   host checks cover literal request layouts, delayed replies, short reads and
   open/read/close errors without bypassing close before rotation. Debug/release
   hardware smokes also confirmed startup and manual/exit file logging; injected
   logging failures remain host-only checks.
   Synchronous configuration/filesystem, clock and entropy senders now also use
   the shared helpers, with literal wire, error propagation and cache/erasure
   host checks. The ARM9 filesystem owner and ARM11 synchronous wrappers now
   live in owned source files; existing fake-backend and real-FatFs tests retain
   handle, locking, replacement and rollback coverage. FTP command dispatch and
   storage completion now
   use focused private handlers with explicit shared ordering/accounting gates;
   existing protocol deadlines and retry limits have names. Host regressions
   cover handler ordering and token consumption alongside the existing protocol,
   cancellation and storage-failure suite. Debug/release hardware checks passed
   binary/ASCII integrity, direct upload resume, Unicode paths, metadata/listings
   and create/rename/delete operations. Staged mode, cancellation and injected
   failures remain covered by host tests rather than these hardware smokes.
   The tick scheduler now separates deadline checks, cleanup, upload, metadata
   and download scheduling while retaining single-owner submission, cancellation
   draining and ACK/final-reply ordering. The sender/filesystem/scheduler
   extractions also passed the scoped debug/release cold-launch transfer and
   shutdown checks above, including NAND firmware/saved-network startup and
   manual/exit logging. Further decomposition should be driven by concrete maintenance
   needs rather than splitting functions solely by size.
4. SD deployment now stages, syncs and verifies new files before exclusive
   publication. Host interruption/failure tests cover retry and preservation of
   old payloads; see [deployment behavior](TESTING.md#sd-deployment). Abandoned
   staging files and legacy partial final files are preserved for inspection.
   Removable-media power-loss behavior remains outside these host tests.

## Saved-network usability

Security-first selection and failed-profile rotation have host coverage. Scoped
debug/release New 3DS XL checks passed three visible NAND profiles (WPA2/AES, WPA1/AES and
Open), distinct protected passwords, DHCP, stronger-AP loss, wrong-key fallback
and successful retry of a sole previously failed profile. Console/AP logs agree
with verified FTP reads; manual/exit diagnostics and clean teardown/shutdown are
logged, and homebrew FTPd was reachable afterward. Separate debug/release cold launches
passed saved WEP-128/DHCP between WPA2 and Open, verified reads and clean shutdown.
A combined release cold launch also passed hidden WPA2/WEP/Open fallback,
hidden-to-visible recovery, rotation of two wrong-key profiles, unfailed Open
preference and successful retries after correcting each protected key. Console
logs confirm WPA2 failures alternating with WEP DHCP timeouts, verified reads
and clean teardown/shutdown. A release cold launch also passed saved WPA2 static
IPv4 and recovery to/from both DHCP profiles, with verified reads and clean logged
teardown/shutdown. Per-profile DEBUG summaries confirmed stronger-profile
selection in both directions across two cold launches near different WPA2 APs,
including a stronger later slot winning. Both profiles were eligible and unfailed;
FTP readiness and clean shutdown were logged. A separate recovery/read check
also observed one equal-reported-RSSI earlier-slot tie. Direct WPA-versus-WEP
ranking and broader security combinations remain outside the scoped tests;
exhaustive ordering permutations retain host coverage. The location-based check
does not establish reliable Pi broadcast-power control.
Hidden saved WPA2 startup and
recovery have separate scoped hardware coverage. The implicit-stream lifetime correction is effective for the tested
New 3DS XL/Pi WPA2-AES scenario: a controlled comparison reproduced the target
error only in the control, and the fixed build completed a 30-transition smoke
test with verified downloads, no retries or console errors, and logged shutdown.
Treat that investigation as closed unless the failure recurs; see
[radio evidence and limits](RADIO.md).

The separate missed-loss behavior is addressed by the
[idle ARP announcement](NETWORK.md#idle-uplink-announcement), with scoped recovery
coverage. The withdrawn firmware keepalive command's behavior remains unknown;
do not reintroduce it without evidence. Broader security/model coverage is a
separate task, not a reason to repeat the completed WPA2 smoke test.

Keep the USB monitor for focused debugging: it has lost uplink reception during
longer runs, including a continuous recording. Establish fresh test-AP beacons and
direct traffic in both directions before interpreting missing packets. Routine
or longer reliability tests may use verified transfers and AP/console logs without
requiring packet recording. Release omits the radio recorder; see the
[instrumentation contract](RADIO.md#diagnostic-transport-recorder).

Hidden WPA1/TKIP and explicit-profile combinations remain unverified. Multiple
explicit INI networks and broader saved-profile formats remain optional extensions.
See [selection policy](SYSTEM-NETWORKS.md#profile-decoding-and-selection).

## Dependency and toolchain assessment

The [assessment and migration plan](DEPENDENCY-ASSESSMENT.md) compare selected
lwIP and Mbed TLS sources with named upstream snapshots. lwIP is updated to the
reviewed snapshot, including ordinary fixes and packet/handshake checks, with
focused host regressions and a reduced mDNS patch. A scoped release cold-start smoke on New 3DS XL
passed NAND firmware/saved-network loading, DHCP, mDNS, a verified download,
shutdown and normal boot; upload/recovery and other modes were not retested. Mbed TLS is now at 3.6.8 and supplies SHA-256
in place of TinyCrypt, including the ARM9 hash-only configuration. Plan the
longer-term crypto-provider migration before the 3.6 support endpoint; the
current upgrade does not extend upstream maintenance.
The remaining source comparison is complete at the recorded upstream heads:
libn3ds adds only unused QTMRAM support, and hostap release ancestry is resolved.
The official FatFs patch 2 and validation before the fork's cluster-shift
calculation are integrated with permanent geometry regressions. Supplicant
PTK-buffer forced erasure is included in the integrated full selected snapshot,
with unchanged native adapters and feature selection. New 3DS XL debug/release
smokes passed cold saved-NAND WPA2 startup, short-outage recovery and verified
reads, with logged clean teardown and FTPd reachable afterward; debug additionally
checked group-key renewal. Release recovered an initial association disconnect
through its normal retry path. Legacy-mode hardware checks for this pin remain
unrun. Keep
the FatFs fork's enabled optimizations without replacing its
tree absent a separate reason. These scoped checks are not an exhaustive audit.
The configured Python floor remains 3.9; any increase must account for the
operator's host and container/CI versions. CI runner/toolchain pin consistency is
also follow-up work, not an automatic local package upgrade.

## Hardware coverage and optional features

Use the [support matrix](RELEASE.md#supported-configurations) to select focused
coverage for a changed behavior or newly supported combination. Request a
repeatable observation or trace before attributing an intermittent failure to a
specific cause.

IPv6, WPA3/PMF, active FTP, FTPS/SFTP, enterprise Wi-Fi, AP mode, NTP and general
ordered command pipelining are optional feature work, not unfinished promises of
the current native FTP implementation. Current time handling assumes an RTC
already synchronized to UTC and a configured fixed FAT timezone offset.
