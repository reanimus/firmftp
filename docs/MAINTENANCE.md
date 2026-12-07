# Maintenance work

This is the engineering follow-up list. Nothing here automatically schedules a hardware test or
changes the supported feature set. [Release limits](RELEASE.md#operational-limits)
separately describe unverified combinations and optional expansion.

## Filesystem latency

[Whole-file response budgets](STORAGE-TIMEOUTS.md) accommodate slow chain
traversal. Unusual directory/allocation scans and NAND OPEN's additional
initialization/key-file work remain unmeasured. Free-space telemetry now uses a bounded incremental FAT16/32 scan; other
whole-file operations remain synchronous. A broader FatFs rewrite or cross-CPU
progress protocol is not currently planned.

## Review coverage

The scoped review candidates below have host regressions. A combined release
smoke on New 3DS also confirmed cold launch with NAND firmware/saved networking,
DHCP, a hash-verified FTP download and logged clean service teardown. Homebrew
FTPd was reachable afterward. This does not exercise the injected failure cases
below or replace the dependency follow-up work.
Reproduce new findings before changing behavior.

| Area | Existing regression coverage and limits |
| --- | --- |
| FTP cancellation/completion | The listed cases now have host regressions: metadata/MFMT and management acceptance boundaries, staged/direct close failures during ABOR, control loss after storage completion but before 226 delivery, and resume offsets/seek failures/backpressure. Missing download-seek adapters now reject promptly. Preserve the distinction between storage completion and client receipt of its reply in future changes. |
| FTP resource pressure | Host regressions now cover retained control pbufs at a two-session limit, reset isolation/reuse, idle 421 under send backpressure, over-ACK cleanup, core close retries/timeouts and real lwIP deferred FIN allocation. Null-PCB accepts and unread-input FIN handling are also covered. These are focused ownership checks, not a maximum-session throughput claim. |
| Security framing/actions | Host regressions cover short/non-Key/oversized EAPOL during serving, subsequent GTK recovery, key callback validation/copy ownership, and per-callback timer gating. The session now delegates malformed EAPOL to the supplicant discard path, checks explicit active stages, and pauses due timers when an earlier callback queues native work. Native debug/release build checks do not establish new hardware coverage. |
| Native lifecycle | The native application host harness covers shutdown precedence over unlock, reload refusal before config I/O while FTP/log storage is owned, totals across history eviction, and saved WPA2/WEP/Open credentials through scan selection, material, auth and erasure. Shutdown requests suppress unlocks; reconnect checks storage ownership before reading the INI. Hardware boundaries are shimmed; this is not new hardware coverage. |
| Radio/NAND | Host regressions cover cancellation/I/O failure at all four HTC FBR accesses, profile-sized synthetic BMI uploads, multi-command mailbox RX/TX and partial failures, and SDIO faults at response/FIFO/data-end/BUSY waits. FBR cancellation now remains cancellation. Private ARM9 dispatch tests cover bounds, read/seek/short-I/O, key-file/device-init failures and close/unmount cleanup; AES hardware and successful physical NAND mounting remain outside these host checks. |
| Configuration/logging bounds | Host regressions cover all six saved records, maximum SSIDs, paired static addresses, all-zero WEP keys and invalid padding; native save-size limits, aligned allocation, short final reads and erasure; aggregate INI field limits and full-file bounds. Valid INI combinations fit the existing serialization buffers. Impossible log reservations now reject before eviction; existing whole-entry streaming/truncation and scrolling checks remain. All-zero WEP keys remain valid binary keys. |

Extend the existing actual-FatFs RAM-disk tests for storage policy and the IPC
dispatcher tests for command validation. Prefer regression coverage of the real
implementation over a parallel model.

## Maintainability work

The application lifecycle, diagnostics, network configuration and radio
orchestration are separated into owned modules. ARM9 filesystem ownership and
IPC dispatch, ARM11 synchronous IPC senders, and FTP command/completion/tick
handlers have explicit boundaries and host regressions. The host-test inventory
checks registration and execution; client tools share private report handling.
SD deployment stages, syncs and verifies files before exclusive publication.
The UI separates shared widgets, settings, editors and timezone navigation while
keeping dialog lifetime and actions in one application-context owner. CI reports
static regional memory budgets for both variants; immutable font tables share
the bounded FCRAM image with timezone data. The map prototype also moves UI/vector
code into page-protected FCRAM; its native mapping and rendering latency await
a focused hardware smoke.
These are completed changes, not an outstanding refactor plan.

Preserve those boundaries when extending behavior. Use the
[architecture](ARCHITECTURE.md), [FTP ownership](FTP.md#core-dispatch-and-completion-boundaries)
and [deployment guide](TESTING.md#sd-deployment) for their contracts. Further
splitting should address a concrete maintenance problem. Inject storage failures
in host tests; removable-media power-loss behavior is not established by mocks.

## Saved-network usability

Security-first selection, failed-profile rotation, hidden saved networks and
paired static/DHCP settings are implemented and have scoped hardware coverage.
Stronger-profile selection passed in both directions across two cold launches;
a separate run observed the earlier-slot tie rule. See
[saved-network coverage](SYSTEM-NETWORKS.md#hardware-coverage) for the tested modes
and [release limits](RELEASE.md) for the support boundary.

Remaining optional hardware coverage includes direct WPA-versus-WEP ranking,
hidden WPA1 or TKIP profiles, explicit-INI hidden profiles and less common WEP configurations.
Full selection permutations retain host coverage. Multiple explicit INI networks
and broader saved-profile encodings are optional extensions, not required fixes.

The [implicit-stream lifetime correction](RADIO.md#implicit-best-effort-stream-lifetime)
is effective for the tested New 3DS XL/Pi WPA2-AES scenario: controlled comparison
and a 30-transition smoke test support it. Treat that investigation as closed
unless the failure recurs. The separate missed-loss case has scoped recovery
coverage with [idle ARP announcements](NETWORK.md#idle-uplink-announcement).
The withdrawn firmware keepalive command's behavior remains unknown; do not
reintroduce it without evidence.

Keep the USB monitor for focused debugging: long captures have lost uplink
reception. Verify current test-AP beacons and traffic in both directions before
interpreting missing packets. Routine reliability checks can use verified
transfers and AP/console logs. Pi transmit-power readback does not establish
reliable RF attenuation; the successful signal-ranking check used physical
placement and measured candidate RSSI instead.

## Dependency and toolchain assessment

The [assessment and migration plan](DEPENDENCY-ASSESSMENT.md) records comparisons
against named snapshots, not continuously current upstream status. The reviewed
lwIP and full selected wpa_supplicant updates are integrated.
[TF-PSA-Crypto 1.3.0](CRYPTO.md) now supplies the crypto primitives; its hardware
validation covers debug cold startup, authentication, rekey and a verified read;
migration validation is complete at that scope. Controlled recovery and a
release-specific hardware smoke were not repeated; see [coverage limits](CRYPTO.md#validation-scope).
TinyCrypt and the old Mbed TLS subset are removed. Official FatFs patch 2 and the
fork's cluster-validation ordering fix are integrated; retain the fork's enabled
optimizations. The inspected libn3ds delta adds only unused QTMRAM support, so
there is no identified reason to replace that pin.

On the preceding crypto provider, scoped integration checks covered cold NAND startup, FTP reads and recovery;
subsequent transfer and saved-network tests cover additional behavior, including
WPA1/AES and WEP-128. These results predate the TF-PSA-Crypto migration. These are not exhaustive
security or hardware audits. Remaining work:

- Retain the TF-PSA-Crypto ownership/resource regressions for later upgrades.
- Retain the Python 3.9 floor unless an explicit migration accounts for the
  operator's host and container/CI versions.

CI uses Ubuntu 26.04, Clang 21 host tests and digest-pinned devkitPro native builds,
with both packages checked after one test/build sequence. Formatter alignment is
complete: clang-format 23.1.7, with a checksum-pinned SFML binary in CI. The
[testing guide](TESTING.md#reproducible-build) explains local/container differences.

## Hardware coverage and optional features

Use the [support matrix](RELEASE.md#supported-configurations) to select focused
coverage for a changed behavior or newly supported combination. Request a
repeatable observation or trace before attributing an intermittent failure to a
specific cause.

IPv6, WPA3/PMF, active FTP, FTPS/SFTP, enterprise Wi-Fi, AP mode and general
ordered command pipelining are optional feature work, not unfinished promises of
the current native FTP implementation. Current time handling assumes an RTC
synchronized to UTC (manually or with Server → Sync time) and an IANA timezone
or legacy fixed FAT offset; see [network behavior](NETWORK.md#manual-ntp-clock-sync).
