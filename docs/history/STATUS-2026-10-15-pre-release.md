# Current status

## Current: mixed soak and AP recovery verified — HARDWARE_PASS

2026-10-15: RELIABILITY-002 passed on unchanged `firmftp-debug-b7166b1b6a07`.
The short retry verified fresh login, active old-control invalidation, write
relocking, the retained direct-upload prefix and binary/ASCII integrity after X
re-unlock. All five jobs passed (three binary, two ASCII); this complements the
246-job, 1813.146-second RELIABILITY-001 soak rather than repeating it.

Native loss occurred at 92.255 seconds; FTP readiness returned at 161.790 seconds
(**69.535 seconds**, same address), after eight rescans and no full radio restart.
Fresh login appears at 174.167 seconds and local unlock at 177.177 seconds.
All attempts cleaned up. Written and synchronized totals both equal 6,616,859
bytes; no I/O errors or ERROR records. The two WARN records are the full-SD root
warning and observed network loss. Memory/pbuf/TCP/auth allocations returned to
zero at exit. Filesystem maximum operation latency was 666 ms before loss and
14 ms after recovery; this is recorded observation, not a responsiveness bound.

The sentinel and 65,536-byte interrupted prefix match on direct SD readback;
only those expected files remain in the parent. Shutdown completed at 199.926
seconds. Exact cold-launch steps and unchanged normal boot were not separately
reported, so this does not complete the explicit ten-launch target.
[Result](../../tests/hardware/RELIABILITY-002-result.json),
[sanitized log](../../tests/hardware/RELIABILITY-002-console.log).

No native change, rebuild or deployment was required. The corrected host client
passed its prior 28 C sanitizer runs / 167 Python tests and this hardware retry.
The earlier passive-wait failure remains recorded accurately in RELIABILITY-001;
no packet capture establishes exactly which teardown packet was lost.

**Ready artifact:** `dist/firmftp-debug-b7166b1b6a07`, SHA-256
`229e829e9cd62babb576d4d4777e26239300dc361e0ee839c029ca690a3cd883`;
mounted payload hash matches. No repeat requested. Remaining release evidence is
the explicitly documented ten-cold-launch target; staged ASCII, changed-address
recovery with this runner and other console/AP combinations remain coverage gaps.
[Completed request](../../TEST_REQUEST.md).

## Previous: soak passed; recovery-client retry prepared

2026-10-15: RELIABILITY-001 completed **1813.146 seconds, 82 concurrent mixed
rounds and 246 verified jobs (123 binary / 123 ASCII)** on unchanged
`firmftp-debug-b7166b1b6a07`. The combined procedure returned FAIL at the passive
old-control socket check; it never tried a fresh post-recovery connection.
The native log shows link loss at 2702.950 seconds and FTP ready again at
2772.163 seconds (69.213 seconds later, same IP), with eight rescans and no full
radio restart. Fresh login, write relock and post-recovery client integrity are
still unverified, so the full recovery gate is not claimed.

Nine GTK updates succeeded before loss (six within the measured soak). All
attempts cleaned up; 269,902,985 written bytes equal synchronized bytes, with no
FTP I/O errors. TCP/pbuf/auth allocations returned to zero at exit; recorded
high-water marks are in the result. Direct SD readback verifies the 1033-byte
sentinel and 65536-byte interrupted-upload prefix. Only those two files remain
in the test parent. Shutdown completed; exact cold-launch/normal-boot observations
were not separately supplied. [Result](../../tests/hardware/RELIABILITY-001-result.json),
[sanitized log](../../tests/hardware/RELIABILITY-001-console.log).

**SOURCE_REVIEWED:** `ftp_server_stop` aborts old controls during teardown. A
passive receive can time out if the reset was lost while offline; that is a
plausible explanation, not packet-capture proof. The original localhost process
restart tests did not model losing the teardown packet. No native change is
justified by this evidence.

**HOST_TESTED:** The corrected runner checks fresh login first, then sends NOOP
on the stale socket and requires EOF/reset within five seconds total and 4096
reply bytes. An accepted NOOP or timeout still fails, with a distinct stage.
A changed DHCP address may leave the old tuple unreachable; that probe then
remains unverified even if fresh login passes. `make test-host` passed 28 C
sanitizer runs and 167 Python tests, including actual C-core direct/staged
recovery and a fake lost-teardown socket that resets only after an outbound probe.
[Host evidence](../../tests/hardware/RELIABILITY-002-host.json).

**Next smallest experiment:** RELIABILITY-002 uses `--seconds 0 --recover` for
one short mixed round, AP restart, fresh login/stale-session/relock checks and
renewed read/write integrity. Do not repeat the successful 30-minute soak.
[Current request](../../TEST_REQUEST.md). Host-only kit:
`dist/reliability-client-82be9d484780.zip`. All 782 native input hashes and the SD
FIRM hash still match the immutable `dist/firmftp-debug-b7166b1b6a07` bundle; no
rebuild/deployment is needed. The separate ten-cold-launch gate, staged ASCII on
hardware and other console/AP models remain unverified.

## Previous: independent display/file log levels — focused HARDWARE_PASS

2026-10-15: `log_display_level` and `log_file_level` independently override the
legacy `log_level` fallback, regardless of INI order. Omitted overrides inherit
`log_level` (INFO by default). File logging still requires `log_file=1`.
File-only records bypass screen scrollback, eviction and redraw accounting.
Automatic exit diagnostics respect each active output; manual L+R continues to
force full detail on enabled outputs. Boot replay uses the file threshold before
screen filtering; preconfiguration DEBUG events cannot be recovered retroactively.
[Configuration and behavior](../LOGGING.md).

**HOST_TESTED:** `make test-host` passed 28 C sanitizer executions and 155 Python
tests. New coverage includes every threshold pair, legacy/override precedence,
disabled/failed files, boot replay, large file-only output and native scroll/redraw
stability. An initial new test incorrectly expected a disabled sink to finish;
it now verifies zero I/O instead. The sandboxed run could not start loopback FTP
servers; the complete suite passed with loopback permission.

**BUILD_VERIFIED:** debug `firmftp-debug-b7166b1b6a07`, 406528 bytes, SHA-256
`229e829e9cd62babb576d4d4777e26239300dc361e0ee839c029ca690a3cd883`.
Release also builds and validates at the same source identity. FCRAM workspace
still ends at `0x20171540`, within its reserved 2 MiB arena.
[Build evidence](../../tests/hardware/LOG-LEVELS-001-build.json).

Bundle: `dist/firmftp-debug-b7166b1b6a07`. LOG-LEVELS-001 requests one short launch
with INFO display and DEBUG file, a client login/listing, scrolling and safe exit.
No FTP writes or outage are needed. Deployed on 2026-10-15 with matching payload
readback; existing INI already selected INFO display / DEBUG file and was preserved
byte-for-byte. The exact prior payload was removed after replacement verification;
26 other baseline files matched. One AppleDouble INI metadata sidecar changed,
recorded separately; actual configuration, firmware, boot.firm and unrelated
payloads matched. [Deployment evidence](../../tests/hardware/LOG-LEVELS-001-deploy.json).
The completed focused result is below; rollback `2373ac09d50e` stays available on the host. Remove the two new INI keys before using an
older build, whose parser rejects unknown settings. [Current request](../../TEST_REQUEST.md).

2026-10-15 result: LOG-LEVELS-001 confirms the correct payload and native
INFO display / DEBUG file settings. The 19,425-byte file retains startup state
and socket DEBUG events plus a complete automatic exit snapshot, with no manual
snapshot or truncation. Two clients authenticated, 16 directory listings completed
(14,897 bytes acknowledged), and service stopped cleanly at 49.512 seconds.
No ERROR records; the only WARN is the expected full-SD root warning. The two
filesystem-error counters correspond to expected LIST -a/-al probes before plain
LIST fallback, not failed browsing. No uploads occurred.

The operator reported completion of the header/scroll/cold-launch/shutdown/remount
procedure. Screen behavior, exact cold-launch steps and normal boot were not
independently captured or separately described; file routing and native exit
behavior are directly verified. Reverse thresholds/disabled-file variants retain
host coverage. No repeat or new build requested.
[Result](../../tests/hardware/LOG-LEVELS-001-result.json),
[sanitized log](../../tests/hardware/LOG-LEVELS-001-console.log).

## Previous: Transmit ASCII and five parallel transfers — focused HARDWARE_PASS

2026-10-15: TRANSMIT-ASCII-003 passed on unchanged `2373ac09d50e`. The operator
increased the server limit to five; SD configuration confirms `max_sessions=5`.
Transmit 5.11.7 retained its five-transfer settings. Five distinct 2 MiB binary
files and three text files uploaded and downloaded through the actual UI.
Activity and console logs establish five overlapping uploads and downloads.
No 421/426/451 replies occurred; all eight readbacks and direct SD hashes match.
Text transfers used TYPE A, including CRLF-to-LF conversion, UTF-8 text/name and
an unterminated final line; binary transfers used TYPE I. ASCII SIZE refusal
was nonblocking. LIST option probing continued to fall back to plain LIST.

Aggregate observed rates were 426.46 KiB/s uploaded stored bytes and 429.75 KiB/s
downloaded wire bytes over each batch's first-start/last-completion interval;
these are combined rates, not per-file guarantees. Shutdown records 10,495,185
bytes written and synchronized, no errors and the expected full-SD warning.
Transmit returned to Quick Connect; server sessions were finally torn down at
local shutdown. Operator completed the START/normal-boot/remount request.
The disposable `firmftp-transmit-2cb507a4dce7` folder remains on SD and host.
No settings or code changes were made by the agent, and no repeat is requested.
[Result](../../tests/hardware/TRANSMIT-ASCII-003-result.json),
[console log](../../tests/hardware/TRANSMIT-ASCII-003-console.log),
[transcript excerpts](../../tests/hardware/TRANSMIT-ASCII-003-transcript-excerpts.txt).

## Previous: ASCII file transfers — focused HARDWARE_PASS

FTP-ASCII-001 implements streaming TYPE A / A N RETR and STOR. SD text uses LF;
NVT transfers use CRLF for newline and CR-NUL for literal CR. Upload decoding
retains one CR across receive boundaries and EOF; other bytes pass unchanged.
File limits and written/synced counters track decoded bytes, while receive-window
credit and received counters track wire bytes. Downloads expand into a bounded
2 KiB session buffer, send at most 1 KiB per call, and await all wire ACKs.
SIZE returns 550 in ASCII mode, and REST requires TYPE I/L 8 (504 otherwise).
Binary transfers/resume, authorization, staged/direct semantics and listings
retain their existing behavior. [Protocol rules](../FTP.md#text-transfers).

**HOST_TESTED:** `make test-host` passed all 28 C sanitizer executions and 155
Python tests. Coverage includes all splits of mixed CRLF/CR-NUL/bare-CR data,
empty/unterminated text, disk failures and cancellation, bounded expansion and
ACK completion, actual lwIP receive-window replenishment, binary regression,
and the operator script against direct/staged C servers over real sockets.
The first focused socket run exposed an all-input-consumed assertion in the host
adapter; it now retains unconsumed input, matching the native ring's contract.
An intermediate handoff-template edit failed syntax validation and was corrected
before the passing full suite. No native test failure is inferred from either.

Debug `firmftp-debug-2373ac09d50e` is **BUILD_VERIFIED**, 406528 bytes, SHA-256
`d3d2ea53141be9143545cd38cce391187ea3eca73364984e27d6766f8021c490`.
Release also builds and validates with the same source identity. The workspace
ends at `0x20171540`, within its reserved 2 MiB FCRAM arena. The debug test bundle
is `dist/firmftp-debug-2373ac09d50e`;
[build evidence](../../tests/hardware/FTP-ASCII-001-build.json).
Deployed `2373ac09d50e` to `/Volumes/Depth` on 2026-10-15; payload readback
matches the packaged SHA-256. Configuration, firmware, logs, normal boot and
unrelated payloads are unchanged (25 baseline files verified). The exact recognized
older firmftp payload was removed; the known-good `b043b4ce6a64` rollback bundle
remains available. [Deployment evidence](../../tests/hardware/FTP-ASCII-001-deploy.json).
2026-10-15: all six scripted hardware checks passed in 2.101 seconds on
`2373ac09d50e` using direct uploads. The main fixture's 37,055 upload wire bytes
became 31,052 stored bytes and 37,059 ASCII download bytes, with independently
verified stored/wire hashes. Standard text-client operations, empty/unterminated
files, SIZE/REST refusals and continued binary resume passed. The matching log
records five uploads, 18 transfers, 31,086 bytes written and synced, and 172,331
download bytes acknowledged, matching the client procedure. No errors; only the
expected full-SD warning. Cleanup is confirmed on SD. The operator reported
completion; exact cold-launch and normal-boot observations were not separately
described. Native staged-mode ASCII remains untested and has host coverage;
the later Transmit follow-up above supplies ordinary-client ASCII evidence.
No repeat of this completed check is requested.
[Result](../../tests/hardware/FTP-ASCII-001-result.json),
[console log](../../tests/hardware/FTP-ASCII-001-console.log),
[archived request](../../tests/hardware/FTP-ASCII-001-request.md).

## Previous: listing compatibility — focused HARDWARE_PASS

FTP-LISTING-001 adds single-file LIST/NLST, keeps directory-content semantics and
literal arguments, and preserves directory-only MLSD. LIST permissions now show
traversal and reflect configured/local write unlock plus FAT's file read-only bit.
Recent files display local HH:MM; older/future dates display YYYY, using the cached
RTC with explicit-year fallback if unavailable. Unexpected STAT/OPEN/DIROPEN errors
return 451 instead of 550; missing/denied and busy targets retain 550/450.

**HOST_TESTED:** 28 C sanitizer executions and 153 Python tests passed, including
the new operator client against direct/staged uploads through actual C code and
real loopback sockets. The initial suite exposed a handoff-generator syntax error;
that was corrected and the final full suite passed. **BUILD_VERIFIED:** debug and
release share source identity `b043b4ce6a64`. Debug is 402432 bytes, SHA-256
`901ac54464cf9cfe91675792b5bd5e3c8b355f41e192dccccdbc0393c3a9d915`.
The current bundle is `dist/firmftp-debug-b043b4ce6a64`;
[build evidence](../../tests/hardware/FTP-LISTING-001-build.json).

Deployed `b043b4ce6a64` to `/Volumes/Depth` on 2026-10-15; payload readback
matches the packaged SHA-256. Configuration, firmware, logs, normal boot and
unrelated payloads are unchanged (25 baseline files verified). The exact recognized
older firmftp payload was removed; the known-good `02a4ca9adf06` rollback bundle
remains available. [Deployment evidence](../../tests/hardware/FTP-LISTING-001-deploy.json).
2026-10-15: all six scripted hardware checks passed in 1.155 seconds on
`b043b4ce6a64`. Recent dates displayed HH:MM; the old-year date and precise MLSD
timestamp checks passed. Single-file listings, directory modes, literal paths,
expected 550 refusals and same-session recovery passed. The 4,113-byte readback
hash matches the independently recomputed fixture; its disposable directory is
absent from SD. The matching log records no errors, the expected full-SD warning,
and 4,113 bytes both written and synchronized before shutdown. The operator
reported completion; cold-launch and normal-boot observations were not separately
described. No physical media-fault testing was performed. This is the known-good
focused listing build; no repeat is requested.
[Result](../../tests/hardware/FTP-LISTING-001-result.json),
[console log](../../tests/hardware/FTP-LISTING-001-console.log),
[archived request](../../tests/hardware/FTP-LISTING-001-request.md).
ASCII file conversion and ordered pipelining remain separate work; neither is
advertised. [Protocol details](../FTP.md), [current request](../../TEST_REQUEST.md).

## Previous: Transmit cancellation/resume — focused HARDWARE_PASS

2026-10-15: TRANSMIT-ABORT-002 passed on unchanged `02a4ca9adf06` using
Transmit 5.11.7 on macOS 27.0.1. Both actual UI cancellation sequences returned
426 then 226; Transmit reported "Aborted successfully." The same control session
remained usable throughout download and upload resume. Download REST offset
24,271,872 and upload REST offset 6,327,296 both produced complete 33,554,432-byte
files matching SHA-256, also verified directly from SD. The previous malformed
command/reconnect issue did not recur. This validates application behavior;
no packet capture was taken to characterize exact urgent/Telnet wire framing.

The first upload was correctly refused while locally locked, then accepted after
operator X unlock. Optional SITE CHMOD remains unsupported/nonblocking, and
LIST -a/-al still fall back to literal plain LIST as designed. Transfer settings
were unchanged; one binary transfer ran at a time. Transmit was disconnected in
its UI. The operator completed START/normal-boot/remount; the matching log records
no ERRORs and exactly 33,554,432 bytes written and synced at shutdown. Only the
expected full-SD export warning appears. The named disposable directory remains.

[Result](../../tests/hardware/TRANSMIT-ABORT-002-result.json),
[console log](../../tests/hardware/TRANSMIT-ABORT-002-console.log),
[transcript excerpts](../../tests/hardware/TRANSMIT-ABORT-002-transcript-excerpts.txt).
No new build or test repeat is needed. Broader listing presentation improvements,
ASCII file conversion and full command pipelining remain separate work; the
original default-parallelism limit is not retested by this single-transfer check.

## Previous: FTP control interoperability — focused HARDWARE_PASS

FTP-INTEROP-001 implements bounded Telnet decoding, command aliases/parameter
forms, LF-only command endings, orderly QUIT and the missing-data-connection 425
reply. LIST arguments remain literal paths as requested; no option parsing.
The new `ftp_interop_client.py` exercises same-session cancellation and verified
upload completion after QUIT inside one unique disposable directory. Broader
listing changes and ASCII file conversion remain separate work.

**HOST_TESTED:** 28 C sanitizer executions and 150 Python tests passed, including
actual lwIP urgent-marked abort and operator-client checks in both upload modes.
The initial sandboxed run could not bind localhost sockets; the final suite passed
with localhost access. Debug and release both build and validate with matching source identities.
Debug `02a4ca9adf06` is 402432 bytes, SHA-256
`10af1e454e406d1ed48f2f266d3c4a0dd4b395735d23cedf9fc764f59d5cdbd8`.
The debug bundle is `dist/firmftp-debug-02a4ca9adf06`;
[build evidence](../../tests/hardware/FTP-INTEROP-001-build.json). The previously tested
`b355cb031ab2` bundle remains unchanged. Deployed `02a4ca9adf06` to the SD on
2026-10-15 with payload readback verified. Existing configuration, firmware, logs,
normal boot payload and unrelated payloads were preserved; the exact verified
superseded firmftp payload was removed.
[Deployment evidence](../../tests/hardware/FTP-INTEROP-001-deploy.json). [Protocol details and review](../FTP.md), [current handoff](../../TEST_REQUEST.md).

2026-10-15: **HARDWARE_PASS** for all six scripted checks in 23.905 seconds.
The matching console log confirms Telnet-framed cancellation and readback on
client 1, then QUIT upload completion before client 1 disconnects. Both file
hashes match independently recomputed fixtures (2,097,169 and 65,537 bytes).
The disposable directory is absent from the remounted SD. Shutdown records
2,162,706 bytes both written and synced, no ERROR records, and only the expected
full-SD export warning. The operator reported completion; exact cold-launch and
normal-boot observations were not separately described. Known-good focused
interoperability build is now `02a4ca9adf06`; prior bundles remain available.
[Result](../../tests/hardware/FTP-INTEROP-001-result.json),
[sanitized log](../../tests/hardware/FTP-INTEROP-001-console.log).
The actual Transmit cancellation follow-up passed as TRANSMIT-ABORT-002 above.
The scripted test alone does not establish native TCP urgent signaling or
ordinary-client behavior. No repeat of the completed scripted check is requested.

## Previous: Transmit UI compatibility — focused passes, default-settings failure

2026-10-15: TRANSMIT-001 exercised Transmit 5.11.7 (821687), macOS 27.0.1,
against unchanged `b355cb031ab2` on the documented console/AP. With two
simultaneous transfers and Binary mode, browsing, nested/empty/Unicode files,
four initial round-trip hashes, shorter overwrite, Unicode rename/move and a
32 MiB interrupted-upload resume/readback passed. REST resumed at 10,194,944
bytes; the final 33,554,432-byte hash matches both the Transmit download and
direct SD readback. Write lock refusal and subsequent local unlock also worked.

This is **not an unqualified client compatibility pass**. Transmit's original
five-transfer setting exhausted the server's configured four sessions (421),
leaving the first batch incomplete. Cancellation received 500 for a malformed
command and closed the control connection; Transmit recovered by reconnecting.
Telnet/urgent abort framing is a hypothesis, not packet-capture evidence.
LIST -a/-al failed before successful plain LIST fallback. SITE CHMOD received
502 without failing the completed transfers. Original fixture timestamps were
not preserved; no MFMT was observed in this UI workflow. These are the next
concrete compatibility follow-ups, along with synthetic read-only LIST permissions.

Original Transmit settings (five transfers, Auto) were restored and the session
disconnected. The operator completed the shutdown/normal-boot/remount request.
The matching console log has no ERROR records, records shutdown and equal
written/synced totals (34,739,026 bytes). No rebuild or deployment was needed.
The unique disposable SD test directory is retained. No further launch requested.
[Result](../../tests/hardware/TRANSMIT-001-result.json),
[console log](../../tests/hardware/TRANSMIT-001-console.log),
[request](../../tests/hardware/TRANSMIT-001-request.md).

## Previous: extended compatibility and reboot resume — focused HARDWARE_PASS


2026-10-14: UPLOAD-RESUME-001 passed both phases on `b355cb031ab2`. The
65,537-byte prefix retained its exact SHA-256 through shutdown/reboot; SIZE/REST/STOR
resumed to 262,162 bytes with the expected complete-file hash. Independent host
recomputation from the deterministic fixture agrees. The test directory is absent.
Both startup logs identify the same build, direct mode and matching written/synced
totals at shutdown; no ERROR records. The second boot recovered automatically
from one failed association attempt before serving. The operator reported
completion of the requested procedure; exact cold-loader steps and normal boot
were not separately confirmed. This does not validate abrupt power loss.

All four compatibility follow-ups now have focused hardware evidence. No further
operator test or deployment is requested for this set. The earlier MKD 451 remains
unexplained; it did not recur in these successful runs. The issued resume request
mistakenly stated 262,161 bytes; actual fixture/report/check agree on 262,162.
[Resume result](../../tests/hardware/UPLOAD-RESUME-001-result.json),
[prepare log](../../tests/hardware/UPLOAD-RESUME-001-prepare.log),
[resume log](../../tests/hardware/UPLOAD-RESUME-001-resume.log).

2026-10-14: `b355cb031ab2` passed all four CLIENT-COMPAT-002 checks in
10.268 seconds during STORAGE-ERROR-001. MFMT/Unicode round trips, a 910-byte
virtual path, a 765-byte/255-UTF-16-unit leaf and invalid-date rejection preserving
contents passed. All three reported 4,111-byte hashes match; cleanup is confirmed
on SD. The new file log is valid UTF-8 with intact accented/Japanese/emoji names,
no ERROR records, and service-stop/shutdown records. Log and mounted config both
confirm direct uploads (changed since the earlier staged-mode deployment).
Payload hash matches. Cold launch and physical shutdown/normal boot were not
separately confirmed beyond the operator's completion report.

The earlier MKD 451 did not recur. Instrumentation was the only native change;
its cause remains unresolved, so this pass is not evidence of a diagnosed fix.
At that point reboot persistence remained **HARDWARE_PENDING** and the next
request covered the two-phase test with the same FIRM; it has now passed above.
No rebuild or SD changes were needed to collect this result.
[Result](../../tests/hardware/STORAGE-ERROR-001-result.json),
[sanitized log](../../tests/hardware/STORAGE-ERROR-001-console.log).

### Implementation and preceding investigation

Implemented all four follow-ups: UTF-8 file logs with bitmap screen fallback;
MFMT timestamp updates with UTC/local conversion, two-second FAT rounding and
write locking; configurable direct uploads retained across normal shutdown/reboot;
and 1,023-byte UTF-8 virtual paths with full 255-UTF-16-unit FAT leaves.
Short-name output also accounts for CP437-to-UTF-8 expansion.

`upload_mode=staged` remains the default. `upload_mode=direct` gives conventional
SIZE/REST/STOR recovery and exclusive FatFs writer locking, with five-second sync
checkpoints. An interrupted direct overwrite leaves partial new contents; staged
mode still preserves the original. No journals, inferred temp ownership or startup
cleanup were added. INFO write-unlock messages identify the selected mode.

**BUILD_VERIFIED:** `firmftp-debug-747a04ffb0e7`, 402432 bytes,
SHA-256 `2f1a6cad03424a273249339c9299109c1c32297ff0f8403014b8fc53e99593d0`.
Release `firmftp-release-747a04ffb0e7` also builds (389120 bytes).
**HOST_TESTED:** 28 C ASan/UBSan runs and 144 Python tests PASS, including
real-protocol restart recovery, both operator clients, native IPC, full FatFs
Unicode capacity and RAM-volume remount persistence. Debug/release/host source
identities match. [Build evidence](../../tests/hardware/CLIENT-COMPAT-BUILD-002.json).
Pinned libn3ds patch reproduces all 25 modified files. Larger result/canonical
scratch uses bounded FCRAM instead of the ARM11 stack. No radio or clock-source
changes. Prior hardware-known-good bundle `0ddc9f60694a` remains preserved.

Deployed `747a04ffb0e7` to `/Volumes/Depth` with matching size/SHA-256 readback.
Only the recognized `0ddc9f60694a` payload was retired; its host bundle remains.
Configuration, firmware, rotating logs, normal boot and unrelated payload files
were byte-preserved during deployment. The operator subsequently requested
`upload_mode=direct`; the SD INI now selects direct uploads, with all other
settings preserved and readback verified. A private original-config backup is
saved locally. [Configuration evidence](../../tests/hardware/CLIENT-COMPAT-002-direct-config.json).
[Deployment evidence](../../tests/hardware/CLIENT-COMPAT-002-deploy.json).

The initial request combined CLIENT-COMPAT-002 with two-phase UPLOAD-RESUME-001.
The first CLIENT-COMPAT-002 run failed after 0.2 seconds with `error_temp`,
before any file check. The old client labeled connect/login/FEAT/MKD collectively
as `connect` and omitted the FTP reply code, so the failing operation is unknown.
The operator confirms the correct build and SD remount. At that time, the mounted `events.log`
was from `0ddc9f60694a`; it is not a log of this failure. No log-error message
or physical write lock was reported. UPLOAD-RESUME-001 remains unrun.
[Failure evidence](../../tests/hardware/CLIENT-COMPAT-002-result.json).

The diagnostic retry failed at `create test directory` with FTP 451 after
successful login and FEAT (0.773 seconds). At that time, the SD had no current-build log;
the operator does not recall the on-screen error number. This establishes a
filesystem-operation failure, not its cause. No transfer or MFMT was attempted.
[Retry evidence](../../tests/hardware/CLIENT-COMPAT-002-retry-1-result.json).

A focused native diagnostic now carries the first failing storage job/result
through cleanup into the FTP negative reply; the host client captures only the
numeric fields. No mutation semantics or SD/radio driver changes. **BUILD_VERIFIED:** `firmftp-debug-b355cb031ab2`, 402432 bytes,
SHA-256 `f46738be5d0080dee36ea2e933ead266dd0053d53b5d7f6f85c277c42f9f0f39`. **HOST_TESTED:** full suite PASS
(28 C sanitizer runs, 147 Python tests); native debug build/map checks PASS.
No release rebuild for this focused diagnostic. STORAGE-ERROR-001 was issued to capture the underlying error automatically, with no screen recollection
required. Deployed with matching size/SHA-256 readback. `upload_mode=direct`,
credentials, firmware, logs, boot files and unrelated payloads were preserved.
Only exact recognized `747a04ffb0e7` was retired from SD; its bundle remains.
[Deployment evidence](../../tests/hardware/STORAGE-ERROR-001-deploy.json).
[Build evidence](../../tests/hardware/STORAGE-ERROR-001-build.json).

2026-10-13: redeployed the same diagnostic build on request; payload readback
verified. At redeployment, the mounted INI selected `upload_mode=staged`; preserved it
exactly, along with firmware, logs, boot files and unrelated payloads.
[Re-deployment evidence](../../tests/hardware/STORAGE-ERROR-001-redeploy-20261013.json).

## Previous hardware-verified: client compatibility — focused HARDWARE_PASS

CLIENT-COMPAT-001 passed all six scripted checks in 0.892 seconds: UTF-8
upload/listing/metadata, resumed-download boundaries, staged upload resume,
out-of-range refusal preserving contents, fact selection, rename and cleanup.
The fixture directory is absent. Payload identity matches; 16 protected files and
four prior rotating logs retain their hashes. INI differs only by the authorized
Pacific offset (-420). One macOS AppleDouble INI sidecar is absent after the
intervening configuration replacement; timing is not established. No ERROR logs;
only the expected broad-root warning. Service stop/shutdown are logged.
[Result](../../tests/hardware/CLIENT-COMPAT-001-result.json),
[sanitized log](../../tests/hardware/CLIENT-COMPAT-001-console.log).

The run exposed an inaccurate documentation claim: that build replaced
non-ASCII bytes with `?` in both console and file logs. FTP/filesystem UTF-8 passes;
file-log UTF-8 preservation is implemented in the new candidate above. No new
artifact was deployed while collecting that result.

Implemented REST download/upload resume, MLSD/MLST/MDTM and OPTS fact selection,
strict UTF-8 filenames under the existing 255-byte path limit, and real FAT dates.
Resumed uploads copy the existing prefix into exclusive staging before receiving
the new tail and committing; original contents survive pre-commit failure.

One optional `timezone_offset_minutes` setting converts local FAT values to/from
UTC. The raw MCU RTC is read as UTC each second; it is never changed by this FIRM.
The operator confirmed synchronizing the raw RTC to UTC before CLIENT-COMPAT-001.
The passing run therefore used the intended UTC clock basis and Pacific offset
(-420). No OS RTC offset is read; the FIRM does not implement NTP.
Historical FAT dates cannot identify their timezone/DST. No second RTC correction.

**HOST_TESTED:** 28 C sanitizer runs and 136 Python tests pass, including real
ftplib compatibility, native FatFs Unicode/timestamps, resume faults/cancellation,
calendar/offset boundaries, and the operator client. Debug/release source IDs match.
**BUILD_VERIFIED:** `firmftp-debug-0ddc9f60694a`, 396800 bytes,
SHA-256 `9e92e200b12b978366743b672e3a783548f64b220436c01c4791cc13515192d0`.
[Build evidence](../../tests/hardware/CLIENT-COMPAT-BUILD-001.json).
Memory sections remain within the same CPU/FCRAM limits; 65 native file handles
and 100 FatFs locks cover concurrent staged resumes. Pinned libn3ds patch reproduces.

Deployed to `/Volumes/Depth` with verified payload readback. INI, firmware, logs,
boot files and unrelated payloads are byte-preserved; only the exact previous
firmftp payload was retired. The INI was later updated at the operator's request
to `timezone_offset_minutes=-420` (Pacific daylight time). [Deployment](../../tests/hardware/CLIENT-COMPAT-001-deploy.json).

The focused run is complete; no repeat is requested. Timestamp consistency passed
with the native RTC bridge after operator-confirmed UTC synchronization. The client
did not measure clock error or drift against an external reference. Cold-launch
procedure, normal boot and ordinary-client UI observations were not inferred from
“Done.” Full M6 release acceptance remains pending. Current compatibility build
`0ddc9f60694a` has the scoped pass above; earlier rollback remains `651a86b1ff87`.
See [FTP behavior](../FTP.md#resume-and-metadata) for current mode-specific limits.

## Previous hardware-verified: file management

FILE-MGMT-001 is **HARDWARE_PASS** for the focused check: all seven client checks
passed in 49.289 seconds, including replacement/readback, early interrupted
replacement preserving the old contents, directory/file moves, open-object and
ancestor locks, and explicit cleanup. The disposable directory is absent from SD.
Config/protected files are unchanged; all three prior rotating logs shifted with
matching hashes. No ERROR records; only the expected broad-root warning. Service
stop and shutdown are logged. [Result](../../tests/hardware/FILE-MGMT-001-result.json),
[sanitized log](../../tests/hardware/FILE-MGMT-001-console.log).

The implementation adds MKD/RMD/DELE/RNFR/RNTO and staged
replacement uploads under the existing authenticated/configured/local write unlock.
FatFs sharing locks are enabled (68 slots); ARM9 checks ancestors and rejects
self-descendant moves using FAT identities, including short aliases. Interrupted
pre-commit uploads preserve the destination; ambiguous commit failures preserve
remaining temporary/backup names for local recovery. No recursive server delete.

Host checks cover actual FatFs locks/aliases/typed mutations/replacement/rollback,
injected metadata failures, delayed FTP operations and real-socket management.
The existing 44,000-byte firmware input buffer moves to the reserved FCRAM arena;
CPU memory limits, stacks, guards and FIRM segment locations remain unchanged.
See [FTP behavior](../FTP.md), [test workflow](../TESTING.md#file-management-candidate)
and the current [request](../../TEST_REQUEST.md). **HOST_TESTED:** 27 C sanitizer runs and 129 Python tests passed. Debug/release
are **BUILD_VERIFIED** with matching source identity. Debug `firmftp-debug-651a86b1ff87`:
392704 bytes, SHA-256 `7ffd9117ed6d3de20c32721709aa18b23801bca9ff3683f7f8facfeacff12b33`.
[Build evidence](../../tests/hardware/FILE-MGMT-BUILD-001.json). The hardware pass is limited to the result scope above.

Deployed with verified SD readback. The existing INI, firmware, all logs and unrelated
payloads were preserved; only the exact previous firmftp payload was retired.
Rollback remains in its host bundle. [Deployment](../../tests/hardware/FILE-MGMT-001-deploy.json).

## Previous hardware-verified: log rotation and documentation consolidation

LOG-ROTATE-001 is **HARDWARE_PASS** for its focused size/count and readback check.
All six downloads matched hashes in 85.033 seconds; the 32 MiB file averaged
400.88 KiB/s. Three files were retained (4096, 4096 and 353 bytes) with matching
build headers, chronological records and shutdown output. Four legacy logs and
17 protected existing files matched their earlier hashes. No ERROR/WARN records
occur in the retained tail; earlier records were evicted as designed.
[Result](../../tests/hardware/LOG-ROTATE-001-result.json),
[sanitized retained log](../../tests/hardware/LOG-ROTATE-001-console.log).

The implementation adds size/count rotation
across builds and boots, recognized-header checks before cleanup, and error-triggered
flush/sync across file boundaries. Defaults are 1 MiB per file and eight files total;
INI controls both. Existing build-named logs remain untouched. The hardware check
used a temporary 4096-byte/three-file limit so one launch could exercise rotation.

Current documentation starts at [INDEX](../INDEX.md). Setup, configuration, FTP,
logging, architecture, build/testing and source references now describe current
behavior. Earlier narratives, experiments and evidence are retained in
[history](../history/STATUS-2026-10-10.md) and `tests/hardware/`; old M4–M6 links point
readers to the current guides. AGENTS.md remains the stable original contract.

**HOST_TESTED:** 26 C sanitizer runs and 125 Python tests passed. Debug and release
are **BUILD_VERIFIED**, with matching source identity. Tested payload `firmftp-debug-6c786392bf20`,
385024 bytes, SHA-256 `4620df71bf85ab267f51026d48cf68bdb9fde11a7fd86ca90fcde965981c5479`.
See [build evidence](../../tests/hardware/LOG-ROTATE-BUILD-001.json). The source adds no radio
or FTP protocol change. File buffers use the existing FCRAM arena; memory limits
and the available DSP RAM guard remain unchanged.

Deployed to /Volumes/Depth with verified payload readback. Only the two rotation
limits were changed to 4096 bytes / three files for the focused test; the original
INI is privately backed up. Legacy logs, firmware, boot files and unrelated payloads
were verified unchanged. See [deployment](../../tests/hardware/LOG-ROTATE-001-deploy.json).
After collecting results, normal rotation limits were restored to 1 MiB/eight files
with verified SD readback and all other configuration bytes preserved. The tested
payload remains available in its host bundle. Explicit cold-launch/physical-shutdown/normal-boot and
visual scroll observations were not inferred from “Done.” Both snapshot beginnings
were evicted; the retained diagnostic tail confirms output. Across-boot retention
and filesystem failure injection remain host-tested.

## Previous hardware-verified behavior

`firmftp-debug-0e3d10a0c698` (M6-ROOT-001): 385024 bytes, SHA-256
`53bb391fed65a1e217ed22f1af829ad2788cc5f1254177a9513ff068429c0009`.
Full-SD export is **HARDWARE_PASS** for its scoped check: all eight client checks
and five round trips passed in 294.766 seconds; direct SD hashes match all uploads,
including 32 MiB. Sentinel and existing protected files are intact. Root WARN appears
before scanning; other warnings are intentional reset/malformed-command probes.
No ERROR records. Measured 32 MiB upload/download: 191.72/290.72 KiB/s.
[Result](../../tests/hardware/M6-ROOT-001-result.json),
[sanitized log](../../tests/hardware/M6-ROOT-001-console.log).

The log records service stop and shutdown; explicit cold-launch/normal-boot
observations were not inferred from “done.” Other root variants have host coverage,
not separate hardware passes. Known recovery-passing rollback: M6-004; the recent
persistent lifecycle does not inherit every older artifact's complete acceptance.

## Supported scope and remaining work

Only the documented 3DS XL / Luma3DS 13.4 and Omada EAP660 WPA2-CCMP setup has
hardware evidence. WPA/TKIP, WEP, WPA3, IPv6, active FTP and encrypted FTP are not
implemented by the native adapter. Other console/AP/firmware combinations remain
unverified. The server supports concurrent sessions, configurable/full-SD roots,
opt-in uploads and indefinite recoverable scanning by operator request.

The focused LOG-ROTATE-001 and FILE-MGMT-001 checks are complete; no repeat is
requested. Explicit cold-launch/normal-boot and independent ordinary-client UI
observations were not supplied for FILE-MGMT-001. Its interrupted upload logged
zero bytes written, so interruption after storage writes retains host coverage.
Remaining release acceptance includes the M6 ten-cold-launch
and 30-minute mixed-transfer gate; no release-wide or
universal compatibility claim is made. Automatic NAND firmware extraction remains
secondary, and no runtime NAND interface has been added.

[Testing](../TESTING.md) indexes earlier evidence and commands. The original long
status narrative is preserved in [history](../history/STATUS-2026-10-10.md).
