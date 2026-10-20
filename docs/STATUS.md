# Current status

## Release and NAND regression — scoped HARDWARE_PASS

Release `ac6ba6670f88` passed a confirmed direct cold launch and loaded NWM v11264
firmware from NAND in 0.652 seconds, applying one key-database entry. All four
reference fingerprints matched. One saved WPA2/AES profile loaded from NAND;
the first connection attempt disconnected, then clean retry reached DHCP/FTP
readiness at 17.925 seconds. One concurrent binary/ASCII round passed in 16.088
seconds, including cancellation/QUIT and hash checks. The retained sentinel also
matched on SD. No ERROR logs or filesystem errors occurred; clean shutdown and
normal boot were confirmed. [Result](../tests/hardware/REVIEW-RELEASE-001-result.json).

The SD firmware override has been restored with all four hashes verified.
Configuration, keys, boot.firm and both debug rollback payloads were preserved;
release remains deployed. [Restoration receipt](../tests/hardware/REVIEW-RELEASE-001-restoration.json).
The release bundle is `dist/firmftp-release-ac6ba6670f88.zip`. No additional
operator test is currently requested. Remaining review work includes measuring
worst-case large/fragmented filesystem latency against the five-second IPC
deadline; the observed 231 ms maximum does not resolve that concern. The review
fixes and validation records are included in this checkpoint. This smoke pass
does not establish a new long soak,
release-mode AP recovery or boot-initialized-key-only NAND loading.

## Review regression — scoped HARDWARE_PASS

Debug `ac6ba6670f88` passed one confirmed cold launch on the existing 3DS XL /
Luma3DS 13.4 and normal WPA2/AES network. The client completed 10 checked jobs
(five binary, five ASCII), including cancellation and QUIT, with a 73.178-second
mixed window. AP loss recovered in 68.558 seconds, old sessions were invalidated,
writes relocked and post-recovery integrity passed. Both retained fixtures match
expected bytes on SD. The log contains no ERROR records and shows clean teardown;
the operator confirmed normal boot afterward.
[Result](../tests/hardware/REVIEW-VALIDATION-001-result.json).

Saved-network loading from NAND passed, but firmware came from the SD override.
That debug run did not test NAND firmware loading; the release run above now
covers that path and release-mode smoke testing. The largest observed
FTP filesystem operation was 238 ms; this does not resolve worst-case timing for
large/fragmented operations. No SD files were changed during result collection.


## Review hardening: IPC, random seeds and packaging — HOST_TESTED / BUILD_VERIFIED

ARM9 now validates complete IPC command shapes and shared-memory ranges before
cache maintenance, then checks bounded path terminators before filesystem
dispatch. Typed output sizes/alignment and directory counts are checked; private
NWM operation checks remain in place. Invalid requests return an argument error.
The reproducible libn3ds patch preserves the full command code through dispatch.

lwIP receives a domain-separated HMAC derivative of device entropy rather than
raw supplicant seed bytes. TCP ISN derivation is unchanged. Packaging now leaves
the active `TEST_REQUEST.md` alone and generates an artifact-scoped smoke check
from canonical dependency/profile inventories. The exact-hash payload cleanup
history has 70 identities (21 added), with a verified refresh helper for future
builds. Release/saved-network documentation now distinguishes the deployed
hardware baseline, historical release evidence and newer untested source.

All 35 C sanitizer runs and 203 Python tests passed. Formatting passed for 124
owned files; dependency reconstruction and diff checks passed. Debug/release
`ac6ba6670f88` passed native FIRM/ELF/map/CPU/ABI validation.
[Build/test evidence](../tests/hardware/REVIEW-HARDENING-003-build.json).
Current binaries are `build/debug/firmftp.firm` and `build/release/firmftp.firm`.
All three review batches are included in this checkpoint; scoped hardware passes
are above. Debug
`firmftp-debug-ac6ba6670f88` is now deployed with verified SD readback; configuration,
boot.firm and known-good `firmftp-debug-e164b29ab060` were preserved.
[Deployment receipt](../tests/hardware/REVIEW-VALIDATION-001-deployment.json).

The [focused validation request](../TEST_REQUEST.md) is prepared as
REVIEW-VALIDATION-001: one debug cold launch, a short concurrent binary/ASCII run,
brief AP-loss recovery and clean shutdown/readback. This debug run passed;
the matching debug bundle is
`dist/firmftp-debug-ac6ba6670f88.zip`. The brief release/NAND smoke run above also passed.

The confirmed correctness findings addressed across these batches are recovery
ownership, accept allocation failure, IPC cache-line ownership/argument validation,
malformed beacon contents, random-seed separation, upload EOF and control close.
The remaining timing concern is the five-second PXI deadline versus potentially
long FatFs operations; it needs measurement before changing deadline policy.
Lower-priority test-discovery/client-helper refactoring and dependency-upgrade
assessment are separate follow-up work, not completed by these fixes.

## Review fixes: upload EOF, control close and scan input — HOST_TESTED / BUILD_VERIFIED

The second review batch preserves storage completion after upload EOF when the
data socket fails, while retaining storage failures and explicit cancellation.
EOF is accepted only after the adapter's receive ring drains into the core;
it does not imply storage synchronization. Graceful control closure now consumes
buffered trailing input/receive credit before closing, so lwIP can send the final
reply and FIN instead of resetting because bytes remain unread.

Malformed beacon contents are discarded and counted before scan observers or
network selection. Other APs remain usable during startup and rescan. Firmware
header/state/channel validation still fails closed. Scan counters saturate, and
`rejected_bss` appears only in the existing DEBUG diagnostic snapshot.

All 34 C sanitizer runs and 198 Python tests passed, including actual lwIP
FIN/RST, unread/refused input, upload storage-fault and malformed-scan regressions.
Formatting passed for 121 owned files. Debug/release `8cac6cf8677c` passed native
FIRM/ELF/map/CPU/ABI validation and include both review batches.
[Build/test evidence](../tests/hardware/REVIEW-RELIABILITY-002-build.json).
These build-directory artifacts have since been superseded by the hardening batch.
Changes remain uncommitted; no new package, SD deployment or hardware pass is
claimed. The deployed known-good payload remains `firmftp-debug-e164b29ab060`.

The hardening batch above addresses IPC validation, seed separation and
packaging/documentation cleanup. Large-operation IPC timing remains unmeasured.

## Review fixes: recovery, accept allocation and IPC lines — HOST_TESTED / BUILD_VERIFIED

The first review batch fixes null-PCB accept callbacks under lwIP allocation
failure, separates historical storage errors from live teardown ownership, and
gives the four configuration/firmware IPC scalar outputs complete cache lines.
A native failed-close latch prevents unsafe recovery or reload even after the
portable FTP core has finished its error cleanup. All 34 C sanitizer runs and
198 Python tests passed, including real lwIP pool-exhaustion/SYN tests and native
storage failure/reload checks. Formatting passed for 121 owned files.

Debug/release `aa1664ac7411` passed native FIRM/ELF/map/CPU/ABI validation.
Both linked ELF files place all four scalar IPC outputs on separate full 32-byte
cache lines. [Build/test/layout evidence](../tests/hardware/REVIEW-RELIABILITY-001-build.json).
These build-directory artifacts have since been superseded by the second batch.
No new package, SD deployment or hardware pass is claimed. The deployed
known-good payload remains `firmftp-debug-e164b29ab060`.

The second batch above addresses the FTP post-EOF/close and malformed-beacon
findings; its remaining-work list is current.

## Return to the regular WPA2 network — scoped HARDWARE_PASS

Debug `e164b29ab060` loaded one saved network from NAND, selected slot 1 with
DHCP, and joined the normal WPA2/AES network. The log confirms FTP readiness at
11.894 s, one successful login and two listing transfers (3,479 bytes
acknowledged), then clean teardown at 35.102 s. No ERROR messages or storage I/O
errors occurred. Two dash-prefixed listing requests returned 550 before
successful fallback. This is a connection/browsing regression pass, not an
upload/download integrity test or release-mode pass.
[Result](../tests/hardware/WPA2-RESTORE-001-result.json).

The mounted INI now selects saved networks/DHCP rather than the earlier restored
explicit-SSID/static-IP backup; those operator settings were left untouched.
[Release status](RELEASE.md) describes current firmware/saved-network loading,
legacy security, verified artifacts and remaining validation. The deployed
payload remains `firmftp-debug-e164b29ab060`; no new deployment or public release
accompanies the documentation refresh.

## WEP credential lifetime correction — scoped HARDWARE_PASS

Source inspection found a definite application bug: explicit INI WEP credentials
were erased after preparation, but preparation retained only the PMK/nonce.
Later authentication read the already-zeroed `settings.wep_key`. Startup and
reconnect both followed this path. Saved-network selection repopulated that
field later and did not have the same lifetime failure. Earlier portable
key/session tests bypassed the native configuration handoff.

`WEP-KEY-LIFETIME-001` copies WEP bytes into private `WifiAuthMaterial`, alongside
the PMK/nonce, before erasing configuration secrets. Authentication consumes
only retained material and copies the key into its bounded pending action;
material is then erased. Explicit and saved networks share this path. The radio
sequence, configured slot, stream, NO_SYNC, IP settings and telemetry are unchanged.
Regression coverage follows INI parsing, preparation, config erasure and delayed
auth initialization, including changed credentials on a second attempt and
failure/cancellation cleanup. A test-only negative control that removes key
retention fails at the new assertion.

Debug/release `e164b29ab060` passed native FIRM/ELF/map/CPU/ABI validation.
All 34 C sanitizer runs and 198 Python tests passed; formatting passed for 121
owned files. [Build evidence](../tests/hardware/WEP-KEY-LIFETIME-001-build.json).
Bundle: `dist/firmftp-debug-e164b29ab060.zip`. Deployed and readback-verified at
`/Volumes/Depth/luma/payloads/firmftp-debug-e164b29ab060.firm`; private configuration
and all nine retained snapshotted files are unchanged. The preceding payload was
removed only after exact comparison with its retained rollback ZIP.
[Deployment receipt](../tests/hardware/WEP-KEY-LIFETIME-001-deployment.json).

The returned `e164b29ab060` log confirms one successful login, directory
listings and a 561,636-byte completed download. It received 738 IP frames and
six ARP frames; all 11 target reports were valid, with zero decryption errors.
Service stopped at 57.560 s with clean teardown and exit diagnostics. Two initial
dash-prefixed listing requests returned 550 before successful listing fallback;
there were no storage I/O errors. The private INI is unchanged.
[Scoped result](../tests/hardware/WEP-KEY-LIFETIME-001-result.json).

This validates explicit INI WEP-128/open-system/slot 0/static IPv4 on the tested
3DS XL and FreshTomato AP. No independent download hash was supplied. Other WEP
lengths, slots, shared-key auth, saved-profile loading, DHCP/reconnect and other
hardware remain unverified. No additional test is required to record this scoped
pass; prior failed experiments remain preserved below.

After this pass, the original pre-legacy-test WPA2 configuration was restored
at the operator's request and readback-verified. IP, FTP and logging settings,
`boot.firm` and all payloads remain unchanged; `e164b29ab060` remains deployed.
[Restoration receipt](../tests/hardware/LEGACY-WIFI-CONFIG-RESTORE-001.json).

## Native static WEP key installation — HARDWARE_FAIL

`WEP-NATIVE-KEY-001`, debug `1b88f487d6e0`, queued the expected one key and zero
SYNCs, but traffic still failed. The returned log contains 14 valid target
reports, 360 decryption errors, zero host data/ARP frames and no FTP sessions.
It stopped at 75.183 s with exit diagnostics. The credential lifetime bug above
explains why aligning command ordering did not correct the actual key bytes.
[Result](../tests/hardware/WEP-NATIVE-KEY-001-result.json).
The prior bundle remains at `dist/firmftp-debug-1b88f487d6e0.zip` for rollback;
its build and deployment records remain archived.

## WEP target counters — scoped HARDWARE_PASS; traffic still HARDWARE_FAIL

The returned `1aec9fa26de7` log contains 12 valid reports (213 bytes each),
no report timeout/rejection, one failed submission followed by successful retry,
and target totals of 7 TX packets, no TX failures/retries, 2,489 RX packets,
1,708 RX errors, 1,171 CRC errors, zero key-cache misses and 445 decryption
errors. The host still received zero data/ARP frames and accepted no FTP
sessions. Service stopped at 65.363 s with exit diagnostics. The counters prove
continued target command progress; they do not identify the exact key failure
or attribute all radio activity to this AP.
[Scoped evidence](../tests/hardware/WEP-TARGET-STATS-001-result.json).

`WEP-TARGET-STATS-001` adds target-side TX/RX/error statistics to DEBUG
snapshots and exit diagnostics. It preserves the failing build's connection
sequence, keys, stream, SYNCs and IP configuration. Sampling updates fixed RAM
at most once per five seconds during WEP IP/service polling, with no periodic
log output. Missing/rejected/malformed replies disable optional sampling rather
than failing the connection. WPA sampling is not enabled.
[Native offsets and diagnostic interpretation](WEP-NATIVE-ORDER.md).

Debug/release `1aec9fa26de7` passed native FIRM/ELF/map/CPU/ABI validation.
The full host suite passed 34 C sanitizer runs and 198 Python tests; formatting
passed for 121 owned files. Tests cover malformed/unaligned reports, alternate
layouts, saturation, duplicate reports, unavailable telemetry and bounded
sampling without altering networking outcomes.
[Build evidence](../tests/hardware/WEP-TARGET-STATS-001-build.json).
Bundle: `dist/firmftp-debug-1aec9fa26de7.zip`.
Deployed/readback-verified, with the INI and all nine retained snapshotted
files unchanged. The previous payload was removed only after exact archive
comparison; its rollback ZIP is retained.
[Deployment receipt](../tests/hardware/WEP-TARGET-STATS-001-deployment.json).
The completed check validates the telemetry only. The next candidate removes
the DSi-derived filler keys and uses native NWM's NO_SYNC static installer,
retaining the counters to compare the next run.

## Native WEP installation order — HARDWARE_FAIL

The operator confirmed that the same WEP connection information works through
3DS System Settings. This is an independent control for the AP/key/console,
not a firmftp pass. [Control evidence](../tests/hardware/WEP-SYSTEM-CONTROL-001-result.json).

Local inspection of the user's existing decrypted NWM module establishes that
open-system WEP installs keys in the CONNECT-event path, whereas shared-key
authentication installs before CONNECT. Calico uses shared-key auth; its ordering
was incorrectly applied to both modes. firmftp now follows the native distinction,
with IP gated on successful key/SYNC submission. The four-slot setup, stream,
credentials and IP settings remain unchanged to isolate this correction.
[Source observations](WEP-NATIVE-ORDER.md) include the binary fingerprint and
addresses without redistributing code or credentials. The new host assertion
fails on the old ordering, but retry `WEP-NATIVE-ORDER-001` failed on hardware.
The current log reached FTP ready at 12.640 s with four keys/eight SYNCs,
zero received data/ARP frames, five submitted IP frames (210 bytes) and no
FTP sessions. Service stopped at 32.384 s with exit diagnostics; no WMI
command error or disconnect was reported.
[Failure evidence](../tests/hardware/WEP-NATIVE-ORDER-001-result.json).
The next experiment reads native target counters without changing the WEP
connection sequence; see [diagnostic plan](WEP-NATIVE-ORDER.md).

Debug/release `3847ddff45e7` passed native FIRM/ELF/map/CPU/ABI validation.
The full host suite passed 34 C sanitizer runs and 198 Python tests; formatting
passed for 121 owned files. [Build evidence](../tests/hardware/WEP-NATIVE-ORDER-001-build.json).
Retry bundle: `dist/firmftp-debug-3847ddff45e7.zip`.
Deployed and readback-verified; private INI and all nine retained snapshotted
files are unchanged. The previous firmftp payload was removed only after exact
comparison with its retained rollback ZIP.
[Deployment receipt](../tests/hardware/WEP-NATIVE-ORDER-001-deployment.json).

## WEP key-slot initialization — HARDWARE_FAIL

The retry also failed. `4d03acfe18e3` reached static-IP/FTP ready at 12.404 s
with four keys/eight SYNC messages submitted, but zero received data/ARP frames
and no FTP sessions. There was no reported WMI command error or disconnect.
Exit diagnostics at 102.090 s showed clean service stop and no retained auth
heap allocation. [Failure evidence](../tests/hardware/WEP-KEY-SLOTS-001-result.json).
Neither stream setup nor four-slot initialization restored traffic. The
subsequent System Settings control succeeded, leading to the native-order
investigation above.

The stream-setup retry did not fix WEP. The operator repeated it with a clean
exit: `e49cf263fffc` associated and reached static-IP/FTP ready at 12.098 s, but
received zero data/ARP frames and accepted no FTP sessions. Five outgoing
IP frames (210 bytes) were submitted. The earlier attempt powered off without
exit diagnostics. [Failure evidence](../tests/hardware/WEP-DATA-STREAM-001-result.json).

Calico initializes all four WEP slots before CONNECT; GBATEK documents this
requirement for DSi firmware. We previously initialized only the selected slot.
This candidate retains the configured key and TX flag only in that slot,
and initializes the other three receive slots with fresh secret filler from
the existing device-seeded MbedTLS CTR_DRBG. It does not install public zero
keys. All four submissions must succeed before connection/IP.
Focused tests cover all selected slots/lengths, failure of each installation,
RNG failure, readiness and cleanup. Applicability to 3DS NWM remains a hypothesis
tested unsuccessfully in `WEP-KEY-SLOTS-001`; see [security](WPA-SUPPLICANT.md).

Debug/release `4d03acfe18e3` passed native FIRM/ELF/map/CPU/ABI validation.
The full host suite passed 34 C sanitizer runs and 198 Python tests; formatting
passed for 121 owned files. [Build evidence](../tests/hardware/WEP-KEY-SLOTS-001-build.json).
Retry bundle: `dist/firmftp-debug-4d03acfe18e3.zip`.
Deployed and readback-verified with the private INI and all nine retained
snapshotted files unchanged. The prior firmftp payload was removed only after
exact comparison with its retained rollback ZIP.
[Deployment receipt](../tests/hardware/WEP-KEY-SLOTS-001-deployment.json).

## WEP data-stream correction — HARDWARE_FAIL

[LEGACY-WIFI-WEP-001 failed](../tests/hardware/LEGACY-WIFI-WEP-001-result.json)
on `5145d50dab1e`: WEP-128 associated and reached static-IP/FTP ready at 13.141 s,
but received zero data frames and accepted no FTP connection. The raw key matched
the expected test key; the operator confirmed AP Key 1 matches INI slot 0.
The AP runs FreshTomato. Static address readiness alone is not traffic evidence.

WEP skipped the best-effort radio stream setup because that command was inside
the WPA-only handshake path. WEP now creates the stream before key SYNC/install
and CONNECT, following pinned Calico ordering and retaining the proven native
NWM 64-byte layout. WPA ordering is unchanged. The new ordering regression
failed against the old code and passes with the fix, including stream-submission
failure stopping before key installation, association and IP startup.
The physical retry failed as recorded above.

Debug/release `e49cf263fffc` passed native FIRM/ELF/map/CPU/ABI validation.
The full host suite passed 34 C sanitizer runs and 198 Python tests; formatting
passed for 121 owned files. [Build evidence](../tests/hardware/WEP-DATA-STREAM-001-build.json).
The retry bundle is `dist/firmftp-debug-e49cf263fffc.zip`.
It is deployed and readback-verified. WEP/static IP configuration and all nine
retained snapshotted files are unchanged; only the previous firmftp SD payload
was removed after exact comparison with its retained rollback ZIP.
[Deployment receipt](../tests/hardware/WEP-DATA-STREAM-001-deployment.json).

## TKIP key-order correction — scoped HARDWARE_PASS

The first WPA1/TKIP run on `4e4bd03d3db6` failed twice within one boot: M4 and
pairwise-key installation completed, then the radio reported MIC failures before
any group-key exchange completed. The SD credentials matched the operator's
supplied test settings. [Sanitized failure](../tests/hardware/LEGACY-WIFI-001-TKIP-result.json).

The adapter had incorrectly swapped TKIP MIC halves after upstream already
converted them to station order. Calico's fields hold raw authenticator-order
PRF/GTK bytes, so its driver swap cannot be copied after the upstream callback.
The corrected adapter passes upstream key bytes unchanged. Directional-key
regression assertions failed on the prior code and pass after correction.
Debug/release `5145d50dab1e` passed native FIRM/ELF/map/CPU/ABI validation;
the full host suite passed 34 C sanitizer runs and 198 Python tests, with
formatting checked for 121 owned files. [Build evidence](../tests/hardware/TKIP-KEY-ORDER-001-build.json).
The retry bundle is `dist/firmftp-debug-5145d50dab1e.zip`. It is deployed with
readback verification; the WPA1/TKIP INI and all nine retained snapshotted files
are unchanged. The failed prior SD payload was removed after exact host-archive
comparison, with its archive retained. [Deployment](../tests/hardware/TKIP-KEY-ORDER-001-deployment.json).
[TKIP-KEY-ORDER-001 passed](../tests/hardware/TKIP-KEY-ORDER-001-result.json):
WPA1/TKIP reached FTP service at 12.685 seconds with both keys installed, one
successful login and seven transfers (5,300 ACKed bytes), then orderly shutdown.
No MIC-failure warnings or ERROR-level messages appeared. The operator reports
that it works fine. Independent file hashes, GTK renewal, exact cold-launch and
normal-boot confirmation remain unreported; the legacy AP model is not recorded.
[WPA1/AES also passed](../tests/hardware/LEGACY-WIFI-AES-001-result.json) on the
same build: initial pairwise/group keys completed, static IPv4/FTP was ready at
12.764 seconds, one login and six transfers ACKed 3,955 bytes, then orderly
shutdown. No ERROR-level messages appeared. File integrity hashes, later rekey,
exact cold-launch/normal-boot observations and legacy AP model remain unreported.
The subsequent WEP-128 check failed as recorded above.
The MIC-failure hold and all cryptographic checks remain enabled.


## Earlier legacy-mode rollout — superseded by the WEP pass above

Explicit INI modes now include WPA1/TKIP, WPA1/AES, WPA2/TKIP and WEP,
with WPA2/AES unchanged as the default. Scanning enforces the selected protocol
and cipher without downgrade. WPA negotiation and rekey remain in upstream
wpa_supplicant; the adapter supplies TKIP key material to NWM (with the correction above). WEP installs
its selected static key after association for open-system auth and before CONNECT
for shared-key auth. TKIP MIC failures
stop traffic and impose a cancellable 60-second reconnect hold.

Saved profiles support documented security types 1 through 7. A controlled
System Settings WEP-128 record confirmed ASCII hex at 0x28 and decoded key
bytes at 0x68. The production parser accepted the latter with its leading zero
intact. [WEP-FORMAT-001](../tests/hardware/WEP-FORMAT-001-result.json) is format
validation only: saved WEP defaults to key slot 0/open-system authentication;
other slots/authentication require explicit INI settings. The raw save, decoded
configuration and SD inspection copy were deleted at the user's request.

Candidate `4e4bd03d3db6` passed the full host suite (34 C sanitizer runs and
190 Python tests), formatting for 121 owned C/C++ files, and debug/release native
FIRM/ELF/map/CPU/ABI validation. Tests cover exact upstream WPA1/WPA2-TKIP
handshake and rekey vectors, duplicate/replayed/bad-MIC messages, key ordering,
mode-specific scan selection, WEP installation/authentication/IP gating, saved
records and INI parity. Build evidence is recorded in
[LEGACY-WIFI-001](../tests/hardware/LEGACY-WIFI-001-build.json).
The debug test bundle is `dist/firmftp-debug-4e4bd03d3db6.zip`; its focused
operator instructions are archived in [LEGACY-WIFI-001](../tests/hardware/LEGACY-WIFI-001-request.md). It was deployed
and readback-verified with the private INI unchanged. The two previous SD payloads
(`4dc2e5b0d5e7`, `b9ef070e38ee`) were removed only after exact comparison with
retained host archives; all other snapshotted boot files are unchanged. See the
[deployment receipt](../tests/hardware/LEGACY-WIFI-001-deployment.json).
The [WPA2/AES baseline](../tests/hardware/LEGACY-WIFI-001-WPA2-result.json)
reached static IPv4/FTP service at 12.697 seconds, logged one successful login
and two transfers, then shut down orderly with no ERROR-level messages. No
independent file hash or exact cold-launch/normal-boot confirmation was supplied.
The operator has prepared WPA1/TKIP, WPA1/AES and WEP-128 AP networks on the
same LAN. `tools/configure_wifi.py` now applies each explicit profile using private
terminal prompts while preserving other INI settings. Eight focused helper tests
passed, plus ten generated configurations accepted by the production C parser.
The helper was included with corrected build `5145d50dab1e`.
WPA1/TKIP and WPA1/AES initial connection and FTP traffic now pass as recorded
above; WEP-128 subsequently passed WEP-KEY-LIFETIME-001. WPA2/TKIP, other WEP
configurations and legacy rekey remain unverified; see [security](WPA-SUPPLICANT.md) and [configuration](CONFIGURATION.md).

## Saved system networks — scoped HARDWARE_PASS, including explicit override

An empty/omitted INI SSID now loads compatible saved networks from NAND. An
explicit SSID bypasses that reader. Saved WPA2 PMKs and each slot's DHCP/static
addressing stay paired; all INI Wi-Fi credential/IP values are ignored without
an explicit SSID. Scanning chooses strongest RSSI, ties by saved-slot order, and
reuses normal persistent recovery. Unsupported/invalid saved records are skipped;
no usable records or unreadable saves stop visibly. No new security mode or
persistent NAND write is introduced.

The bounded read-only loader follows active DISA/DPFS/IVFC copies, validates the
hash paths of consumed blocks, walks live SAVE allocation/directory metadata,
and extracts only CFG Wi-Fi blocks. It does not validate the save CMAC. Sources,
limits and flag-layout uncertainties: [SYSTEM-NETWORKS](SYSTEM-NETWORKS.md).

Candidate `4dc2e5b0d5e7` passed 34 C sanitizer runs, 189 Python tests, formatting
for 119 owned files, and debug/release FIRM/ELF/map/CPU/ABI validation. Synthetic
fixtures cover save layouts, hashes, allocation chains, CFG records, ignored INI
fields, native cleanup and 500 interleaved strongest-AP/key selection events.
[Build evidence](../tests/hardware/SYSTEM-NETWORK-001-build.json) and the focused
[SYSTEM-NETWORK-001 handoff](../TEST_REQUEST.md) accompany
`dist/firmftp-debug-4dc2e5b0d5e7.zip`. Candidate debug `4dc2e5b0d5e7` is deployed
with payload/config readback verification. The INI SSID is cleared for the saved
network test; all other INI bytes, including IP fields and debug file logging,
are preserved. The original INI is backed up privately off-card. All 19 other
snapshotted files are unchanged; no old payloads were removed. See the
[deployment receipt](../tests/hardware/SYSTEM-NETWORK-001-deployment.json).
[SYSTEM-NETWORK-001 passed](../tests/hardware/SYSTEM-NETWORK-001-result.json):
one saved profile loaded at 0.218 s, slot 1 selected DHCP at 5.137 s and FTP was
ready at 13.092 s. Retained INI static settings were ignored (`dhcp_lease=1`,
`static_ip=0`). One login, browsing and a completed file download were logged;
five transfers ACKed 580,979 bytes including listings. No ERROR logs or IP conflict;
the only WARN was the configured sensitive root. Two storage errors were LIST
`/-a` and `/-al` probes before ordinary browsing/download. Service stopped and
cleared its address; shutdown was requested at 55.781 s. The operator replied
"Done." Exact cold launch/normal boot and an independent download hash were not
separately confirmed; multiple saved APs and saved static settings remain untested.

The original private INI has now been restored byte-for-byte for
[SYSTEM-NETWORK-002](../TEST_REQUEST.md), using the same payload with explicit
SSID/static IP settings. All 20 original snapshotted files match; the payload
hash is unchanged. [Preparation receipt](../tests/hardware/SYSTEM-NETWORK-002-preparation.json).
[SYSTEM-NETWORK-002 passed](../tests/hardware/SYSTEM-NETWORK-002-result.json):
explicit INI settings reached STATIC IP READY and FTP SERVING at 11.911 s,
with no saved-network loading/selection messages. One login and four listing
transfers ACKed 4,082 bytes; local write unlock was accepted. There were no ERROR
logs or IP conflict. The configured sensitive root generated one WARN; two
storage errors were LIST option probes. Service stopped at 142.392 s and cleared
its address. Exact cold-launch/normal-boot observations remain unconfirmed.

The operator also reported stale bottom-screen `FTP: OFF / Writes: OFF / Root:
pending config` text. That was an unconditional startup line on row 5, separate
from live status beginning at row 10. The redundant startup line is removed;
the live display remains unchanged. Debug/release `b9ef070e38ee` passed native
FIRM/layout validation; formatting passed for 119 owned C/C++ files. Matching
host tests passed and `dist/firmftp-debug-b9ef070e38ee.zip` is packaged. The debug
payload is deployed with readback verification; all 10 snapshotted existing
files, including the INI, boot.firm and previous payload, are unchanged. See
[deployment receipt](../tests/hardware/DISPLAY-STATUS-001-deployment.json) and
[display check](../tests/hardware/DISPLAY-STATUS-001-request.md). The operator
reported that the display works correctly; this is a scoped visual HARDWARE_PASS,
not an additional cold-boot or transfer-integrity claim.
The five superseded SD payloads were removed after checking archived artifact
hashes; the current `4dc2e5b0d5e7` payload, INI and other payloads were preserved.

## Manual IPv4 — focused HARDWARE_PASS

The INI supports `ip_mode=static`, required `ip_address` / `ip_netmask`, and an
optional `ip_gateway` defaulting to 0.0.0.0 (local subnet only). Omitted mode still
selects DHCP. Native and host parsing reject incomplete/ambiguous settings,
malformed dotted decimal, invalid subnet masks and invalid/off-subnet gateways.
Static mode uses lwIP ACD before starting FTP, sends no DHCP, retries conflicts
through normal recovery and reapplies settings on reconnection. Details and
examples: [configuration](CONFIGURATION.md#manual-ipv4).

Build `56169cfa6dbd` passed 32 C sanitizer runs, 183 Python tests, formatting for
112 owned files and both debug/release FIRM/ELF/map/CPU/ABI validation. Tests cover
both modes, omitted gateway, routing, ACD conflicts, actual-lwIP FTP/PASV,
transfer/storage cleanup and restart. [Build evidence](../tests/hardware/STATIC-IP-001-build.json).
The debug bundle is `dist/firmftp-debug-56169cfa6dbd.zip`, with the focused
[STATIC-IP-001 handoff](../tests/hardware/STATIC-IP-001-request.md). Debug `56169cfa6dbd` is now deployed with readback verification. The existing
static-IP INI and all 18 snapshotted configuration/boot/payload/firmware/key files
were preserved, with no removals. The later `firmftp.ini.defaults` reference was
copied separately beside the INI; runtime source still matches the immutable
bundle. [Deployment receipt](../tests/hardware/STATIC-IP-001-deployment.json).
[STATIC-IP-001 passed](../tests/hardware/STATIC-IP-001-result.json) on the documented
3DS XL: static checking started at 5.462 s and FTP was ready at 12.965 s, with the
configured address and an omitted gateway (0.0.0.0). The log records DHCP off,
no address conflict, one login and two completed directory listings (3479 bytes).
There are no ERROR logs; the only WARN is the configured sensitive export root.
The two filesystem errors are rejected LIST /-a and /-al probes before successful
plain listings. Service stopped at 32.002 s, the address was cleared, and shutdown
was requested at 32.007 s. The operator reports everything working correctly.

This is a startup/browsing pass, not evidence of a checksummed file download,
routed gateway traffic, physical conflict/recovery, exact cold-launch procedure
or normal-boot verification. No repeat requested for the scoped check. Release
is not deployed; preceding NAND evidence remains scoped to its existing build.

## Read-only NAND firmware loading

NAND-002 **HARDWARE_PASS** for NAND loading with boot-initialized keys on the
retail 3DS XL: build `3fdc0c769805` loaded NWM v11264 at 1.088 s with zero applied
key-database entries, reached FTP service at 12.973 s, and completed directory
browsing. There were no ERROR logs; the WARN was the configured full-SD export.
Two rejected LIST option probes (`/-a`, `/-al`) explain the filesystem-error
counters; subsequent listings succeeded. Shutdown was requested at 38.365 s.
Normal boot, the exact cold-launch procedure and a verified file-download hash
were not explicitly reported for this run. [Result](../tests/hardware/NAND-002-result.json).

NAND-003 **HARDWARE_PASS** for explicit key-file loading with the **same payload
and INI**: NWM v11264 loaded at 1.329 s with one applied key-database entry,
FTP service began at 14.023 s, and six listings completed. No ERROR logs; the
same full-SD WARN and two rejected LIST option probes occurred. Shutdown was
requested at 23.603 s. [Result](../tests/hardware/NAND-003-result.json).
This demonstrates explicit loading, not that boot keys were insufficient.
Cold-launch steps, normal boot and a file-download hash were not explicitly
reconfirmed. Other console models and NWM versions remain unverified.

NAND-001 **HARDWARE_FAIL** remains recorded: `be207b3e6a75` rejected the leading
zero-offset partition with NCSD result 302. NAND-002's parser correction matches
GodMode9 and retains overlap/physical/declared bounds checks.
[Failure record](../tests/hardware/NAND-001-result.json).

The current candidate implements automatic loading of installed NWM from SysNAND.
Any explicitly supplied SD blob selects the SD override path; incomplete sets
fail. Type 4 is selected by the validated literal-pool slot, including older
main sizes, and differing reference fingerprints warn once. See
[FIRMWARE](FIRMWARE.md) for source selection, validation and limitations.

`nand_keys_path` defaults to `sd:/gm9/out/aeskeydb.bin`, GodMode9's dump location.
The bounded reader selects only required key families, installs volatile AES
slots, and erases its working buffer. Missing files retain boot-initialized keys;
present malformed or applicable encrypted records fail visibly. NAND remains
private, read-only, and unmounted before FTP startup. No keys or blobs are bundled.

Retry candidate `firmftp-debug-3fdc0c769805` (482304 bytes) and release variant
`firmftp-release-3fdc0c769805` (467968 bytes) pass native FIRM/map checks.
All 31 C sanitizer runs and 182 Python tests pass; 110 owned files pass formatting.
The host suite covers parser integrity/bounds, literal-pool selection, key records,
configuration parity, SD override/cancellation cleanup, and rejection of NAND
writes/trim. [Original loader validation](../tests/hardware/NAND-001-build.json);
[retry validation](../tests/hardware/NAND-002-build.json).
The requested paired test is complete; no hardware request is pending. The AES
key database and firmware directory have been restored to their original SD
locations with matching contents. The INI retains the actual key-file override
`sd:/gm9/support/aeskeydb.bin`; its other settings, existing payloads and boot.firm
are unchanged. Because the explicit firmware directory is restored, subsequent
launches use SD firmware. NAND loading remains available when that override is
absent. No new runtime code or rebuilt artifact was needed after these runs.

The hardware-tested release remains `5c794d7df4c4` below.

The earlier warning-only build `875e48ae0b03` passed 28 C sanitizer runs and 181
Python tests before NAND integration. Its
[record](../tests/hardware/FIRMWARE-COMPAT-001-build.json) remains scoped to that
source; older firmware compatibility is not established by warning acceptance.

## Local build environment

Local builds now use digest-pinned `3dsfirmdev:latest`; the compiler and required
FIRM helper identities match the previous image. `make doctor`, debug/release
builds and the full host suite (28 C sanitizer runs, 179 Python tests) pass.
Build `40a7453804a9` also includes the rewritten agent guide. Its release ARM9/ARM11
images match `bbf89eba6cb5` byte-for-byte after source-ID substitution.
[Validation record](../tests/hardware/BUILDER-001-build.json).
GitHub Actions retains its separately pinned public devkitPro image. No SD
deployment or new hardware run was performed; the hardware-tested baseline below
is unchanged. Build outputs are in `build/debug/` and `build/release/`; no new
bundle was created for this environment change.

## C/C++ readability cleanup

Project-owned C/C++ now uses the OpenTitan-inspired [maintenance style](CODING_STYLE.md):
consistent formatting and braces, expanded owner/buffer/length names, named public
parameters, and comments on lifetimes, completion, byte-ring logging and recovery.
`make format` / `make check-format` use clang-format 23.1.3; CI pins the same version
and wheel hash. Python is outside this style policy. Its changes are limited to
formatter/build tooling and tests that extract the reformatted C declarations.
Upstream dependencies, generated vectors, compiler standards and wire/INI formats
are unchanged.

`bbf89eba6cb5` debug/release both build and validate. All 28 C sanitizer runs and
179 Python tests pass; all 101 selected files pass the formatting check. A literal
audit preserves string/numeric contents and order. Both release ARM9/ARM11 binary
images are byte-identical to hardware-tested `5c794d7df4c4` after substituting only
the embedded source ID. [Validation record](../tests/hardware/READABILITY-001-build.json).
The new bundle is `dist/firmftp-release-bbf89eba6cb5.zip`; it has not been deployed
or physically tested. `5c794d7df4c4` remains the hardware-tested release. The
current handoff describes a focused smoke check if deployment is requested.

## Subsystem naming cleanup

Milestone-prefixed source files, APIs, types, build identity macros and diagnostic
tools now use subsystem/purpose names. The local libn3ds patch and its verified
recipe are updated together; pinned upstream commits are unchanged. Obsolete
handoff generators were removed and their dependency inventory consolidated in
`tools/hardware_request.py`. Legacy formats and historical evidence stay readable.
See [implementation naming](ARCHITECTURE.md#implementation-naming).

`5c794d7df4c4` debug/release both build and validate. All 28 C sanitizer runs and
177 Python tests pass, including current/legacy deployment formats and replay of
renamed/deleted source files. The libn3ds subset reconstructs from pinned sources;
replaying the actual dirty-source patch reproduces all 894 build inputs and removes
all 59 obsolete paths. [Validation record](../tests/hardware/NAMING-001-build.json).
The release artifact is `dist/firmftp-release-5c794d7df4c4.zip`. The focused
[NAMING-001 hardware check](../tests/hardware/NAMING-001-result.json) passed:
three concurrent binary/ASCII jobs in 25.654 seconds, verified SD sentinel,
one completed group rekey, zero filesystem/I/O errors and clean service shutdown.
FTP readiness took 13.483 seconds on one attempt. Written and synced totals both
match at 4,357,531 bytes; only WARN is the configured full-SD export.
`5c794d7df4c4` is now the latest hardware-tested release for this scope;
`63abf930fc76` remains available for rollback. The matching debug binary has not
been run. Exact cold-launch procedure, normal boot and independent Transmit
browsing were not separately confirmed in this response; no repetition count,
new soak or AP-loss result is inferred. No repeat is requested.

## Dependency submodules

The repository now pins seven top-level submodules plus libn3ds's existing
nested FatFs revision. Generated library subsets are ignored; original-file
inventories, the preparation recipe and local patches stay in the main repository.
At migration, all 677 selected library files reproduced baseline `31e3b51` byte-for-byte.
Official Mbed TLS 3.6.5 matches the original 22 imported files exactly.
[Dependency workflow](DEPENDENCIES.md).

Host checks passed 28 C sanitizer runs and 176 Python tests. Debug/release
`df57bdc32317` both build and validate. All four ARM9/ARM11 binaries are identical
to the corresponding `63abf930fc76` binaries after substituting the embedded
12-character source ID. No native behavior change or SD deployment is involved.
The hardware-tested release and its evidence below remain the operational baseline.

A fresh recursive clone regenerated all 677 library files and reproduced the
release FIRM, ELF, raw binaries and disassembly listings exactly. Linker maps
match after normalizing temporary GCC object filenames. The complete source
archive verifies all 896 build inputs offline without Git metadata or upstream
checkouts. [Validation record](../tests/hardware/SUBMODULES-001-build.json).
Migration commit: `377aca6`. No new hardware run is requested.

## Release candidate — focused HARDWARE_PASS

The packaged release candidate keeps the native implementation used by
`firmftp-debug-b7166b1b6a07`. Changes are documentation, host test tooling and
packaging. Native code is unchanged; a new source identity is still required.
The release-mode binary passed its own short hardware smoke check in
[RELEASE-CHECK-001](../tests/hardware/RELEASE-CHECK-001-result.json): ordinary-client
browsing, three concurrent binary/ASCII jobs, cancellation/reconnect, direct SD
sentinel verification and orderly shutdown. Startup retried one association
disconnect and reached FTP ready at 18.055 seconds. Written and synced totals
both equal 4,357,531 bytes; no I/O errors or ERROR log records. The two filesystem
error counters are expected LIST -a/-al probes before plain-listing fallback.

`make doctor`, `make test-host`, `make` and `make release` passed: 28 C sanitizer
runs, 169 Python tests, FIRM/header/map/memory and ARM9/ARM11 CPU/ABI checks.
All 782 native input hashes match the hardware-tested baseline.
[Build evidence](../tests/hardware/RELEASE-CHECK-001-build.json).

| Candidate | Bytes | FIRM SHA-256 |
| --- | ---: | --- |
| `firmftp-debug-63abf930fc76` | 406528 | `c785c5985284adbc858b5d52387189eb9d948be6c6ed51b6534b669c2edce45d` |
| `firmftp-release-63abf930fc76` | 389120 | `1b5c24d22ce4abb17e5e55a4b7462ffd65c8d434a96d5bcc077d8ecab80e9bf1` |

Bundles: `dist/firmftp-release-63abf930fc76.zip` and
`dist/firmftp-debug-63abf930fc76.zip`, each with symbols, source, checksums,
evidence and its own exact handoff. Release is now hardware-tested; the matching
new debug binary has not been run. Immutable bundles retain their original pending
handoff; post-build hardware evidence is recorded separately.

## Established evidence

| Area | Evidence / result |
| --- | --- |
| Earlier release-mode pass | `firmftp-release-63abf930fc76`; focused [hardware pass](../tests/hardware/RELEASE-CHECK-001-result.json); see RELEASE.md for the deployed baseline |
| Debug soak/recovery baseline | `firmftp-debug-b7166b1b6a07`, 406528 bytes, SHA-256 `229e829e9cd62babb576d4d4777e26239300dc361e0ee839c029ca690a3cd883` |
| Independent log thresholds | [LOG-LEVELS-001](../tests/hardware/LOG-LEVELS-001-result.json): INFO display / DEBUG file, automatic exit detail |
| Concurrent mixed soak | [RELIABILITY-001](../tests/hardware/RELIABILITY-001-result.json): 1813.146 seconds, 82 rounds, 246 passing binary/ASCII jobs; initial passive stale-socket test failed |
| Recovery retry | [RELIABILITY-002](../tests/hardware/RELIABILITY-002-result.json): fresh login, old-session invalidation, write relock, binary/ASCII integrity after unlock; FTP ready 69.535 seconds after loss |
| Recovery storage/cleanup | Sentinel and 65536-byte interrupted prefix match on SD; 6616859 written and synced bytes; no I/O errors, clean teardown/shutdown |
| Ordinary clients | Transmit browsing, file management, cancellation/resume, ASCII and parallel transfers; linked evidence in [Testing](TESTING.md) |

Earlier failures remain recorded; RELIABILITY-002 does not rewrite the failed
combined result of RELIABILITY-001. The latter's completed soak remains valid.
Only the documented 3DS XL / Luma3DS 13.4 / Omada EAP660 WPA2-CCMP setup is tested.

## Remaining validation

The latest release-mode binary has not received a hardware smoke check. Legacy
rekeying, WPA2/TKIP, alternate WEP configurations/reconnect, multiple saved-network
selection and saved static IP remain unverified on hardware. Staged ASCII is
host-tested but lacks a dedicated hardware run. Other console/AP combinations
remain unverified. See [release status](RELEASE.md) for exact scopes and the
implemented strongest-candidate selection limitation.

The original ten explicit cold-launch/normal-boot observations are incomplete;
ordinary use can add evidence. A changed DHCP address is normal recovery, not an
additional acceptance gate. Existing mixed-soak and recovery passes remain valid
for their named artifacts; no repeat soak or lengthy AP outage is requested here.

NAND firmware loading, saved-network fallback and WPA1/WEP support are implemented.
WPA3, IPv6, active/encrypted FTP, enterprise Wi-Fi and AP mode remain optional scope
expansions. No public release has been published. Earlier release deployments and
results are preserved in [the evidence index](TESTING.md), not current deployment
instructions. The pre-release history remains in
[STATUS-2026-10-15-pre-release.md](history/STATUS-2026-10-15-pre-release.md).
