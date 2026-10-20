# Maintenance work

This is the current follow-up list after commit `6a23b22` and the debug/release
`ac6ba6670f88` hardware checks. It replaces historical milestone TODOs as the
place to choose work. Nothing here automatically schedules a hardware test or
changes the supported feature set. [Release limits](RELEASE.md#remaining-validation-and-limits)
separately describe unverified combinations and optional expansion.

## Filesystem latency: measured, practical budgets implemented

A local diagnostic deletion of a scattered 1 GiB / 32 KiB-cluster file took
54.776 seconds and succeeded. The prior five-second response ceiling could not
accommodate that valid workload. Whole-file operations now receive ten minutes;
FTP inactivity and log rotation coordinate with that storage wait. See
[the sizing calculation and limits](STORAGE-TIMEOUTS.md).

Host/build validation covers the new policy, and the ordinary-card regression
passed in [STORAGE-TIMEOUTS-001](../tests/hardware/STORAGE-TIMEOUTS-001-result.json). The user chose a practical expected-usage budget rather than
sizing for maximum files with 512-byte clusters. Unusual directory/allocation
scans and NAND OPEN's additional initialization/key-file work remain unmeasured.
No incremental FatFs rewrite or cross-CPU progress protocol is planned here.

## Next: triage remaining review candidates with host regressions

These lower-priority observations were not all independently confirmed or fixed
by the first review batches. Reproduce and decide expected behavior before
changing code; do not present the whole list as established defects.

| Area | Investigation / desired coverage |
| --- | --- |
| FTP cancellation/completion | ABOR during metadata/management jobs; close failure during ABOR; control loss after publication but before 226; missing seek adapter and download resume. Distinguish a published file from successful protocol completion. |
| FTP resource pressure | Retained control pbufs at the configured session limit, idle 421 handling, over-ACK/error cleanup and unsuccessful close retries. Null-PCB accepts and unread-input FIN handling are already fixed/tested. |
| Security framing/actions | Non-Key, short or oversized EAPOL during serving; key index/algorithm/length validation; timer dispatch while native actions are queued; explicit stage predicates instead of enum-order assumptions. Existing supplicant vector/queue/error tests remain the starting point. |
| Native lifecycle | Input priority, reload while storage is owned, accounting across attempt-history eviction, and saved-profile credential lifetime through scan/material/auth. Test the application handoff, not only isolated parsers. |
| Radio/NAND | Cancellation during HTC FBR configuration, realistic large BMI/HTC/mailbox transfers, SDIO errors during transfer waits, and private NAND-dispatch fault paths. |
| Configuration/logging bounds | Aggregate valid fields hitting the intermediate 512-byte Wi-Fi/FTP serialization buffers; explicit ring-reservation bounds. Assess all-zero saved WEP keys against valid key semantics rather than declaring any zero-containing key invalid. |

The review's blanket claim that ARM9 filesystem policy lacks host coverage is
incorrect: `test_fs_handles.c` includes the actual patched `fs.c`, and
`test_file_management_fs.c` exercises it with real FatFs on a RAM disk. Extend
missing cases there. The IPC dispatcher now has its own guarded-path tests.
The TCP ISN key already derives from PMK plus per-attempt entropy; it is not the
long-term PMK used directly for each ISN. The separate lwIP seed leak was fixed.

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

Each scan selects the strongest compatible configured network, with saved-slot
order breaking ties. There is no failure-aware candidate rotation: a strongest
profile with wrong credentials can be selected again on every scan. If improving
multi-profile behavior, add bounded per-profile retry/cooldown selection while
preserving each profile's paired IP settings and no silent security downgrade.
Hidden AP discovery and broader profile-format support are separate features.

## Dependency and toolchain assessment

Pins are reproducible; currency and security impact still need a separate audit.
Compare upstream changes/advisories with the **selected files and enabled code**,
verify hostap release-tag ancestry, and assess the SHA-256 provider's maintenance
status. Do not infer exposure from an upstream version number or repin blindly.
No live upstream currency check was performed during this documentation cleanup.
The configured Python floor remains 3.9; any increase must account for the
operator's host and container/CI versions. CI runner/toolchain pin consistency is
also follow-up work, not an automatic local package upgrade.

## Hardware coverage and optional features

Current release NAND loading and debug AP recovery passed. Earlier long-soak,
boot-key-only NAND, legacy-mode and client results retain their original scopes.
WPA2/TKIP, broader WEP/rekey combinations, multiple saved profiles/static IP,
staged ASCII and other consoles/APs have no complete hardware matrix. Request a
focused test when supporting one of those combinations, not a blanket repeat of
all past milestones. The initial connection retries in the latest runs have no
proven cause; a regression investigation needs a repeatable observation or trace.

IPv6, WPA3/PMF, active FTP, FTPS/SFTP, enterprise Wi-Fi, AP mode, NTP and general
ordered command pipelining are optional feature work, not unfinished promises of
the current native FTP implementation. Current time handling assumes an RTC
already synchronized to UTC and a configured fixed FAT timezone offset.

## Completed review items

Recovery ownership, null-PCB accepts, IPC cache-line allocation and validation,
malformed beacon filtering, lwIP entropy separation, upload EOF preservation,
control-input draining, package request isolation and verified payload-history
refresh are implemented. Host/native verification and hardware scopes are linked
from [STATUS](STATUS.md). Documentation now separates current guidance from
[archived status](history/STATUS-2026-10-20.md) and
[test history](history/TESTING-2026-10-20.md); archive pending labels are not tasks.
