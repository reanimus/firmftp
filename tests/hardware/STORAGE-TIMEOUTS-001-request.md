# STORAGE-TIMEOUTS-001 — HARDWARE_PENDING

**Question:** Does the ten-minute whole-file storage allowance preserve ordinary
FTP behavior on the regular SD card? No pathological media or AP outage is needed.

**Source revision / dirty-tree patch digest:** 6a23b22c328b3042df7f8bf14f738da86dc55b78; dirty=True.
source.patch SHA-256 `9a2a64bb3f7ee69c91d94899779289b9089e511ba8bf1bf17ce4c31d362caa5f`.
Build-input SHA-256 `d44726cacf87977e695d64cdd11002416b75041bcc403e68cff4c94da0dbf029`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 489984 /
`36323dabb3997a4afd09b8d46cc642e1f7fb36cca19f65e1f78db087c5a9adf9`.
**Build mode / embedded build ID:** release / `firmftp-release-d44726cacf87`.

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

**Changed since known-good release `ac6ba6670f88`:** Whole-file operations
(open/truncate, seek, delete/remove/replace, upload-open and free-space queries)
have a ten-minute IPC response allowance. Short operations retain five seconds.
FTP inactivity excludes actual storage waits; logging coordinates with long
rotation deletions and reports queue backpressure without a platform panic.
Host tests and both native builds passed; hardware evidence remains pending.

**Console / network:** Existing 3DS XL, Luma3DS 13.4 and regular WPA2 network.
Cold-launch directly through Luma without visiting HOME Menu.

**Deployment / permitted writes:** Verified payload is already at
`sd:/luma/payloads/firmftp-release-d44726cacf87.firm` on `/Volumes/Depth`.
Existing configuration, keys, firmware, boot.firm and old payloads were preserved.
Use ordinary backed-up media. File logging may append/rotate as configured.
FTP mutations must stay in new disposable test directories within the existing
export root. No changes to network configuration are needed.

## Steps

1. Eject the SD normally. Launch the new payload from full power-off and verify
   build ID `firmftp-release-d44726cacf87`. Wait for FTP ready and press X to
   unlock writes.
2. From the repository directory, run:

   ```sh
   python3 tools/compatibility_client.py --report local/storage-timeouts/compatibility-result.json
   ```

   Enter the displayed address and existing credentials at its private prompts.
   Use `--port` if the configured port differs from 2121. This checks upload,
   download, resumed reads/writes, metadata, rename and deletion in a fresh
   disposable directory. It should print PASS. Keep the console running for step 3.
3. In Transmit, create a new disposable directory, upload an ordinary non-secret
   file, then replace it with a smaller local file of the same name. Download the
   replacement to a separate local directory and compare it with the uploaded
   version (`shasum -a 256` on both copies). Delete only these test files and the
   empty test directory, then disconnect.
4. Press START for safe shutdown. Confirm normal boot, shut down normally, and
   remount the SD at `/Volumes/Depth` for log collection.

**Expected sequence / pass:** Scan, connect, acquire IP, FTP ready; client PASS,
replacement readback matches, no storage timeout/panic, clean shutdown and normal
boot. This ordinary regression does not validate a ten-minute hardware operation.

**Failure checkpoints:** If startup is not ready after roughly a minute, record
build ID, last stage and error; connection retries themselves remain unbounded.
On a client failure preserve its report/test directory and use START. Record any
unresponsive shutdown; do not cut power during a write or remove mounted media.
Raw logs may contain private paths/addresses; keep them local.

**Rollback:** Select retained `firmftp-release-ac6ba6670f88.firm` in Luma.
Do not replace boot.firm or change the existing private configuration.

**Requested observations:** Displayed build, cold-launch procedure, client report,
overwrite/hash result, errors if any, clean START shutdown and normal boot.
