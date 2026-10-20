# REVIEW-VALIDATION-001 — HARDWARE_PENDING

**Question:** Do the three review-fix batches preserve cold startup, native
ARM9/ARM11 IPC and cache behavior, mixed FTP transfers and recovery on the known
console? This is a focused regression, not a new long-duration qualification.

**Source revision / dirty-tree patch digest:** 7afadbccf7a5a6172f8d933d9c38ad2f680c7dcc; dirty=True.
source.patch SHA-256 `e324d0c67ba99d702e380ce6104eece493f9b73436ac83ef83d4a0017e133d5b`.
Build-input SHA-256 `ac6ba6670f88a7463b83854b9eee16aab59287354d6f254576bb59334457757b`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 504832 /
`3103e18c7dd3483023054c384c0cf89c4e113f69e91e6089bc10f105c5b7dd53`.
**Build mode / embedded build ID:** debug / `firmftp-debug-ac6ba6670f88`.

**Dependencies / expected firmware profile and hashes:**
| Component | Pinned revision | Use / license |
| --- | --- | --- |
| open_agb_firm | `401c3dff900f658d3edf77ababcfaf5dca54a0a8` | startup/build/linker reference; unmodified base built first GPL-3.0-or-later |
| libn3ds | `ccbb6a94d60bea2e6a1901263251636b192bad3f` | Pinned submodule; selected build copy generated offline with patches/libn3ds-platform.patch. FatFs remains its pinned nested submodule. GPL-3.0-or-later; per-file notices retained |
| fatfs | `1cb54bc00235c93b33c76b0de4267bc10015562d` | nested libn3ds dependency, unmodified FatFs permissive, see libraries/libn3ds/libraries/fatfs/LICENSE.txt |
| tinycrypt | `cf24c907a61c01bc2c4e1ee0ae24457c27a840a2` | Unmodified SHA-256 and utilities only; exact file hashes in libraries/tinycrypt.upstream.json. No other cryptographic algorithms linked. BSD-3-Clause; licenses/tinycrypt.txt |
| mbedtls_sha1 | `e185d7fd85499c8ce5ca2a54f5cf8fe7dbe3f8df` | Unmodified portable SHA-1, AES-128 and CTR_DRBG plus prerequisite headers; exact hashes in libraries/mbedtls-sha1.upstream.json. Crypto backend for upstream supplicant, bounded device entropy and private DRBG. No TLS/PSA/assembly/OS runtime. All 22 selected files verified identical to official v3.6.5; no crypto changes. Apache-2.0 choice; licenses/mbedtls.txt; original dual-license header retained |
| lwip | `77dcd25a72509eb83f72b033d219b1d40cd8eb95` | Unmodified core/IPv4/Ethernet and headers; exact hashes in libraries/lwip.upstream.json. NO_SYS=1 raw API IPv4/UDP/DHCP/ARP/ACD/ICMP/TCP. IPv6, sockets, netconn and upstream apps disabled. BSD-3-Clause; licenses/lwip.txt |
| wpa_supplicant | `9c6ac75f731cf64f7b91af95325caa1a49f9676e` | Linked upstream RSN/WPA state machine, IE/key processing, PBKDF2/HMAC/PRF/AES wrap and selected utility code. Fixed-arena native OS/timer/RNG/crypto and NWM driver adapters. Exact original hashes and local header patch in libraries/wpa_supplicant.upstream.json and patches/wpa_supplicant-native-includes.patch. Native WPA2/CCMP, WPA1/TKIP, WPA1/AES, WPA2/TKIP and static WEP are exposed by explicit configuration. See docs/RELEASE.md for scoped hardware evidence; WPA3 is not exposed. BSD-3-Clause; licenses/wpa_supplicant.txt |
| godmode9_reference | `f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2` | Read-only NAND/AES/keydb and NCCH/TMD/LZSS reference; AES register sequence adapted in source/arm9/nwm_native.c, no GodMode9 filesystem/runtime imported. GPL-3.0; adapted AES sequence, licenses/godmode9.txt |

Runtime firmware comes from the console: NAND by default, explicit SD blobs override it. Reference fingerprint differences warn about compatibility; firmware and keys are not bundled.

Profile `ar6014-nwm-11264`: SDIO `0271:0201`, chip `0d000001`, BMI `2300006f` / type 2.

| File | Reference bytes | SHA-256 |
| --- | ---: | --- |
| database.bin | 488 | `58da8ad2fea337e962d372f63fba639ec4b2bc9c6d5d812e00fa920304d59e03` |
| main_type4.bin | 42475 | `99eefbd87d843bef410f954c97eb9d1ec15d60aa2baf680849b12a33bf33d70b` |
| stub_code.bin | 790 | `c9605f17190be86b6a7aa54cc474b05992b3a91f9ea9801d4e2cf54827fa17ea` |
| stub_data.bin | 56 | `3487dcfde4fc771a7a5daa2ad8a3ff345b66bf048eb4e661cfa82d070c6d2d5d` |

**Changed since deployed `firmftp-debug-e164b29ab060`:** Recovery uses live
storage ownership with failed-close safety; null-PCB accepts are handled; IPC
outputs own complete cache lines; ARM9 validates command shapes, ranges, typed
outputs and bounded paths; upload EOF survives later data-socket failure while
storage completes; graceful control close drains unread input; malformed beacon
contents are discarded; lwIP receives a domain-separated entropy derivative.
Packaging and deployment-history tooling were also hardened.

**Existing evidence:** 35 C sanitizer runs and 203 Python tests passed; debug and
release native FIRM/ELF/map/CPU/ABI checks passed. See
`tests/hardware/REVIEW-HARDENING-003-build.json` and the two preceding review build
records. Fault injection belongs in those host tests: this request does not
attempt invalid IPC pointers, deliberate SD faults or malformed RF transmissions.

**Console / launch:** Existing 3DS XL, Luma3DS 13.4. One full power-off launch,
directly through Luma without visiting HOME Menu.

**AP / configuration:** Normal 2.4 GHz WPA2/AES network on the Omada setup.
Preserve the current saved-network/DHCP configuration. Mounted configuration was
checked only for non-secret test prerequisites: port 2121, five sessions,
writes enabled, direct uploads, display INFO and file DEBUG. Close Transmit and
other FTP clients during the scripted run. No legacy-network retest is required.

**SD files / permitted writes:** New payload only at
`sd:/luma/payloads/firmftp-debug-ac6ba6670f88.firm`; preserve the existing INI,
private firmware/keys and known-good payload. Logs may append/rotate. FTP writes
are confined to the runner's newly created `firmftp-reliability-<random>` directory
beneath the configured export root. Successful child checks remove only their
own files/empty directories; failed checks retain evidence. Active fixtures are
bounded below 16 MiB. No NAND writes or changes to boot.firm.

## Procedure

1. Deploy the verified bundle, keeping rollback available:

   ```sh
   python3 tools/prepare_sd.py --bundle dist/firmftp-debug-ac6ba6670f88 --sd-root /Volumes/Depth --reuse-config --keep-old
   ```

   Eject normally, then cold-launch the new payload. Verify displayed build
   `firmftp-debug-ac6ba6670f88`. Observe firmware/config loading, scanning,
   association, acquired IP and FTP readiness. Do not edit configuration for this
   run. The log will establish which firmware source was actually used.

2. From the repository root in an interactive terminal, run:

   ```sh
   python3 tools/reliability_client.py --seconds 60 --workers 2 --upload-mode direct --recover --build-id firmftp-debug-ac6ba6670f88 --report local/review-validation-001/result.json
   ```

   Enter the address and credentials at the private prompts. Press X when asked
   and confirm the local write unlock. The client runs concurrent binary/ASCII
   integrity, directory/file operations, cancellation and QUIT checks. Sixty
   seconds is a minimum mixed-test window: complete rounds may take longer.
   Choose a fresh report path for any retry; the runner refuses to overwrite one.

3. At the recovery prompt, be ready before continuing. Restart the serving AP
   promptly when told a partial upload is open. Keep the console powered on.
   Observe actual network loss/seeking, then FTP ready with writes locked. No
   deliberate multi-minute outage is needed. With two APs, recovery only counts
   if the console actually reports loss; roaming without loss is inconclusive.
   Follow the prompts for the current address and the second X unlock. The
   script checks old-session invalidation, retained data, write relock and fresh
   binary/ASCII integrity after recovery.

4. After PASS, press START and allow clean shutdown. Confirm normal boot still
   works, shut down normally and remount the card at `/Volumes/Depth` for log and
   retained-fixture readback. Leave the reported test directory intact. No A log
   save is needed. An L+R diagnostic snapshot is optional on an unexpected error.

## Pass conditions and failure checkpoints

- Correct build reaches FTP readiness; no unexpected IPC/storage failures.
- Client reports PASS with hash checks, observed loss/recovery, old-session
  invalidation, relock and post-recovery integrity all passing.
- START shuts down cleanly; normal boot remains functional. Review the saved log
  for errors, teardown ownership and counters; verify retained fixture bytes on
  SD against the runner's deterministic data and report.
- If startup is not ready after roughly one minute, record the last stage/error.
  If recovery has not returned within roughly two minutes after the AP is usable,
  record that observation and stop the test. These are observation checkpoints,
  not changes to the application's indefinite recovery behavior.
- On FAIL, preserve report, test directory and console log, and use START.
  Report an unresponsive exit separately. Do not cut power during writes or
  remove mounted media. Avoid putting private addresses, names or raw logs in Git.

**Rollback:** Select the retained `firmftp-debug-e164b29ab060` payload through
Luma, or redeploy its verified bundle with `--reuse-config --keep-old`. Do not
replace the normal boot payload or modify private inputs to diagnose a regression.

**Requested result fields:** Displayed build ID; cold-launch procedure; readiness
outcome; client report path/result; observed network loss and recovery time;
post-recovery hash results; START and normal-boot outcomes; remounted SD/log
availability. Record any deviation from the expected AP or configuration.
The runner's internal test ID remains RELIABILITY-002; associate its report with
this request and the recorded build ID. Hardware status remains pending until
results are collected.

**Coverage limits / follow-up:** Host tests deterministically cover invalid IPC,
allocation exhaustion, post-EOF reset timing, storage-error ownership and malformed
beacons; this hardware run verifies integration, not reproduction of every fault.
It does not settle the five-second IPC deadline versus worst-case large/fragmented
FatFs operations. That requires a separate timing experiment. After debug passes,
package the already built matching release and run a cold-start plus one mixed
round (`--seconds 0`, without `--recover`, fresh report and release build ID) to
check optimization/layout differences. No repeat of the old milestone counts or
30-minute soak is requested here.
