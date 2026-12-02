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
| FTP cancellation/completion | The listed cases now have host regressions: metadata/MFMT and management acceptance boundaries, staged/direct close failures during ABOR, control loss after storage completion but before 226 delivery, and resume offsets/seek failures/backpressure. Missing download-seek adapters now reject promptly. Preserve the distinction between storage completion and client receipt of its reply in future changes. |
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
hardware confirmation. Hidden saved WPA2 startup and recovery have scoped hardware
coverage. The implicit-stream lifetime correction is effective for the tested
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

Other hidden security modes and explicit profiles remain unverified. Multiple
explicit INI networks and broader saved-profile formats remain optional extensions.
See [selection policy](SYSTEM-NETWORKS.md#profile-decoding-and-selection).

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
