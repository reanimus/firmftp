# Current status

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
[STATIC-IP-001 handoff](../TEST_REQUEST.md). Debug `56169cfa6dbd` is now deployed with readback verification. The existing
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
| Current release | `firmftp-release-63abf930fc76`; focused [hardware pass](../tests/hardware/RELEASE-CHECK-001-result.json) |
| Debug soak/recovery baseline | `firmftp-debug-b7166b1b6a07`, 406528 bytes, SHA-256 `229e829e9cd62babb576d4d4777e26239300dc361e0ee839c029ca690a3cd883` |
| Independent log thresholds | [LOG-LEVELS-001](../tests/hardware/LOG-LEVELS-001-result.json): INFO display / DEBUG file, automatic exit detail |
| Concurrent mixed soak | [RELIABILITY-001](../tests/hardware/RELIABILITY-001-result.json): 1813.146 seconds, 82 rounds, 246 passing binary/ASCII jobs; initial passive stale-socket test failed |
| Recovery retry | [RELIABILITY-002](../tests/hardware/RELIABILITY-002-result.json): fresh login, old-session invalidation, write relock, binary/ASCII integrity after unlock; FTP ready 69.535 seconds after loss |
| Recovery storage/cleanup | Sentinel and 65536-byte interrupted prefix match on SD; 6616859 written and synced bytes; no I/O errors, clean teardown/shutdown |
| Ordinary clients | Transmit browsing, file management, cancellation/resume, ASCII and parallel transfers; linked evidence in [Testing](TESTING.md) |

Earlier failures remain recorded; RELIABILITY-002 does not rewrite the failed
combined result of RELIABILITY-001. The latter's completed soak remains valid.
Only the documented 3DS XL / Luma3DS 13.4 / Omada EAP660 WPA2-CCMP setup is tested.

## Remaining acceptance

- Explicit cold-launch/normal-boot record: original target ten launches, which
  can accumulate through ordinary use. Generic “done” is not an exact count.

A changed DHCP address is ordinary reconnection, not an additional release gate
(operator decision, 2026-10-15). Old sessions are discarded; clients use the new
current address. The test client's old-address probe can be inconclusive if that
address is unreachable; this is a client-test limitation, not a distinct recovery
mode to implement. Staged ASCII remains host-tested rather than hardware-tested;
other console/AP combinations are unverified. See [release scope](RELEASE.md).

Release `firmftp-release-63abf930fc76` was deployed on operator request with
readback verification. All 25 snapshotted configuration/boot/payload/firmware/log
files are unchanged; b7166b1b6a07 remains on SD for rollback. No files were removed.
[Deployment receipt](../tests/hardware/RELEASE-CHECK-001-deploy.json).
The release hardware smoke check passed; no repeat is requested and no public
publication has occurred. Automatic NAND firmware extraction remains
secondary; WPA/TKIP, WEP, WPA3, IPv6, active/encrypted FTP remain outside this release.

[Completed handoff](../TEST_REQUEST.md) links the exact candidate procedure and result.
[Detailed development history](history/STATUS-2026-10-15-pre-release.md) preserves
prior changes/results; [older history](history/STATUS-2026-10-10.md) covers early work.
