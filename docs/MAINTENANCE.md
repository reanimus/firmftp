# Maintenance work

This is the engineering follow-up list. Nothing here automatically schedules a hardware test or
changes the supported feature set. [Release limits](RELEASE.md#operational-limits)
separately describe unverified combinations and optional expansion.

## Filesystem latency

[Whole-file response budgets](STORAGE-TIMEOUTS.md) accommodate slow chain
traversal. Unusual directory/allocation scans and NAND OPEN's additional
initialization/key-file work remain unmeasured. An incremental FatFs rewrite or
cross-CPU progress protocol is not currently planned.

## Next: triage remaining review candidates with host regressions

These are investigation candidates, not established defects. Reproduce the
behavior and define the expected outcome before changing code.

| Area | Investigation / desired coverage |
| --- | --- |
| FTP cancellation/completion | ABOR during metadata/management jobs; close failure during ABOR; control loss after publication but before 226; missing seek adapter and download resume. Distinguish a published file from successful protocol completion. |
| FTP resource pressure | Retained control pbufs at the configured session limit, idle 421 handling, over-ACK/error cleanup and unsuccessful close retries. Null-PCB accepts and unread-input FIN handling are already fixed/tested. |
| Security framing/actions | Non-Key, short or oversized EAPOL during serving; key index/algorithm/length validation; timer dispatch while native actions are queued; explicit stage predicates instead of enum-order assumptions. Existing supplicant vector/queue/error tests remain the starting point. |
| Native lifecycle | Input priority, reload while storage is owned, accounting across attempt-history eviction, and saved-profile credential lifetime through scan/material/auth. Test the application handoff, not only isolated parsers. |
| Radio/NAND | Cancellation during HTC FBR configuration, realistic large BMI/HTC/mailbox transfers, SDIO errors during transfer waits, and private NAND-dispatch fault paths. |
| Configuration/logging bounds | Aggregate valid fields hitting the intermediate 512-byte Wi-Fi/FTP serialization buffers; explicit ring-reservation bounds. Assess all-zero saved WEP keys against valid key semantics rather than declaring any zero-containing key invalid. |

Extend the existing actual-FatFs RAM-disk tests for storage policy and the IPC
dispatcher tests for command validation. Prefer regression coverage of the real
implementation over a parallel model.

## Maintainability work

Prioritize changes that make those tests easier to express, preserving tested
behavior in small steps:

1. Extract application lifecycle and diagnostic formatting from the large
   `source/arm11/main.c`. Remove obsolete nonce-pool/probe paths only after
   verifying callers and compatibility obligations. Correct the remaining
   WPA2-only diagnostic labels for WEP/TKIP; they currently describe legacy field
   names, not the actual negotiated security mode.
2. Make the host-test inventory explicit and checked so new C tests cannot be
   silently omitted. Normalize sanitizer/compiler flags where target differences
   allow. Share client prompting/report-writing helpers and consistent exclusive
   report creation without losing each client's safety checks.
3. Reduce duplicated IPC layout constants/positional contracts. Consider moving
   project filesystem policy out of the donor patch into owned code while
   retaining its real FatFs tests. Split large FTP dispatch/completion functions
   and name protocol deadlines/constants as their behavior is touched.
4. Make interrupted SD payload deployment recoverable through a verified
   temporary file and rename. Today the final path is written directly: an
   interrupted copy is refused on retry because its contents differ, requiring
   inspection/removal of that specific partial payload. Never auto-delete an
   unrecognized file merely because its name resembles a payload.

## Saved-network usability

Security-first selection and failed-profile rotation are implemented with host
coverage; multi-profile fallback and saved open-network connectivity still need
hardware confirmation. Hidden saved WPA2 startup and short-outage recovery have
scoped hardware passes. Investigate the radio assertion seen during a
visible-to-hidden recovery without assuming either successful check resolves it.
Investigate the separate missed-loss case (short hidden-to-visible restart,
healthy polling, no disconnect event). A monitor capture confirmed AP station
deletion and a sub-second beacon interruption while the console remained
associated. Any repeat must first establish bidirectional capture reception;
no captured notification is not proof none was sent. A post-authentication idle keepalive
candidate was withdrawn after DHCP/IP reception failed; establish the firmware
behavior before trying another keepalive command or timing change.
The host-generated [idle ARP announcement](NETWORK.md#idle-uplink-announcement)
passed one scoped hidden-to-visible recovery check with fresh DHCP/download.
Assess repeatability; the triggering wireless exchange remains unverified because
the USB monitor missed the test AP even during a calibration transfer.
A capture-helper change that preserves the monitor interface passed two
consecutive passive capture/download checks with live preview, direct traffic
in both directions, no truncation and no kernel drops. The guarded
visible-to-hidden check failed recovery: wireless authentication/association
succeeded, but the capture showed repeated AP EAPOL message 1 without message 2,
then deauthentication. Matching console diagnostics show message 1 received,
message 2 submitted to the radio, then a target-error indication with no
supplicant error. Investigate reconnect transmit/stream state against the pinned
native/reference sequence; the underlying trigger is not established. Source
review found and corrected a 64-byte versus 63-byte CREATE_PSTREAM wire-format
mismatch. Controlled checks after three completed rekeys at 30-second intervals
show a pass with the old body and both a pass and the same target error with
the corrected body. Matching console logs confirm the count and command length;
the failing capture again lacks message 2. The correction does not eliminate
the failure. Investigate retained reconnect transmit/stream state and timing;
do not infer a failure-rate change from these few trials. See
[radio evidence](RADIO.md). Preserve the terminal stop on target errors.
Debug builds now have a compile-time gated metadata recorder for stream events,
command submission and first-fault status. A guarded failure preserved identical
first-fault records through automatic, L+R and exit snapshots: CREATE and M2
mailbox writes completed before a fresh status read detected the target error,
with credits available. The rescan stream bitmap remained set without observed
timeouts. The native NWM bitmap guard confirms that the transport should retain implicit
stream state across connections. A host-tested correction suppresses duplicate
CREATE and recreates after a valid timeout. Two guarded checks passed with
complete captured handshakes, verified downloads and no radio restart. The
expanded recorder directly confirmed one initial CREATE and none on reconnect,
with no timeout events or lost history. Both successes included an AP_NOT_FOUND
scan, unlike the instrumented failing baseline. Repeatability and the cause of
the assertion remain unestablished; a timing-matched comparison would strengthen
causal evidence. Release omits the recorder. See the
[instrumentation contract](RADIO.md#diagnostic-transport-recorder).
Do not run further AP transitions until the same capture demonstrates test-AP
beacons and direct traffic in both directions. Capture-process readiness alone
is insufficient; preserve complete authentication/EAPOL diagnostics for failures.
Other hidden security modes and explicit profiles remain unverified.
Multiple explicit INI networks and broader
saved-profile formats remain optional extensions. See [selection policy](SYSTEM-NETWORKS.md#profile-decoding-and-selection).

## Dependency and toolchain assessment

Pins are reproducible; currency and security impact still need a separate audit.
Compare upstream changes/advisories with the **selected files and enabled code**,
verify hostap release-tag ancestry, and assess the SHA-256 provider's maintenance
status. Do not infer exposure from an upstream version number or repin blindly.
Dependency pinning alone does not establish current security status.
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
