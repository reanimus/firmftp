# REVIEW-RELEASE-001 — scoped HARDWARE_PASS

**Result:** Release cold launch and NAND NWM v11264 loading passed, followed by
binary/ASCII integrity, SD readback and clean shutdown. The operator confirmed
normal boot afterward. The SD firmware override has been restored and verified.
[Sanitized result](tests/hardware/REVIEW-RELEASE-001-result.json) /
[restoration receipt](tests/hardware/REVIEW-RELEASE-001-restoration.json).
The procedure below is retained for provenance; no repeat is requested.

**Question:** Does release `ac6ba6670f88` cold-start with NAND firmware loading
through the new IPC guards, then pass one mixed binary/ASCII transfer round and
clean shutdown? Debug of the same source passed REVIEW-VALIDATION-001 using SD
firmware; this request covers the remaining source-path and build-mode gaps.

**Source revision / dirty-tree patch digest:** 7afadbccf7a5a6172f8d933d9c38ad2f680c7dcc; dirty=True.
source.patch SHA-256 `e324d0c67ba99d702e380ce6104eece493f9b73436ac83ef83d4a0017e133d5b`.
Build-input SHA-256 `ac6ba6670f88a7463b83854b9eee16aab59287354d6f254576bb59334457757b`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 485888 /
`357639b116da90f064294a0453fedca8d1eb4480c3247b8575c7f65b24ac5775`.
**Build mode / embedded build ID:** release / `firmftp-release-ac6ba6670f88`.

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

**Changed since known-good debug:** Same reviewed source inputs, release build
instead of debug. The SD firmware override directory has been temporarily renamed
so none of its four expected blob paths exists. AES key files and the INI are
unchanged; this run does not independently distinguish boot-initialized keys from
key-file loading. No NAND writes are involved.

**Deployment:** Verified on `/Volumes/Depth`; see
`tests/hardware/REVIEW-RELEASE-001-deployment.json`.
Payload: `sd:/luma/payloads/firmftp-release-ac6ba6670f88.firm`.
Preserved debug payloads: `ac6ba6670f88` and `e164b29ab060`.
Original firmware directory: `sd:/3ds/firmftp/firmware/ar6014-nwm-11264`.
Temporary backup: `sd:/3ds/firmftp/firmware/ar6014-nwm-11264.disabled-review-release-001`.
All four blob contents were verified unchanged after the rename. The directory
has since been restored, with hashes verified; see the restoration receipt.

**Console / launch / AP:** Existing 3DS XL, Luma3DS 13.4. One full power-off launch
directly through Luma without visiting HOME Menu. Use the normal WPA2/AES network
and existing saved-network/DHCP settings. No AP restart or outage required.

**Preconditions / permitted writes:** Backed-up SD, trusted LAN. Existing port
2121, direct uploads, writes enabled and at least two sessions. Close other FTP
clients. File logs may append/rotate. The client creates only its unique
`firmftp-reliability-<random>` directory beneath the configured root; successful
child checks remove their exact fixtures and empty directories. Failed checks
retain evidence. No bootloader/configuration/key changes or destructive SD tests.

## Steps

1. Safely eject the SD card. Cold-launch **firmftp-release-ac6ba6670f88**.
   Verify the displayed build ID. Expect NAND firmware loading, scanning,
   association, DHCP and FTP readiness. The saved log must confirm firmware
   loaded from NAND; merely reaching FTP ready is insufficient for that check.
2. From the repository root in an interactive terminal:

   ```sh
   python3 tools/reliability_client.py --seconds 0 --workers 2 --upload-mode direct --build-id firmftp-release-ac6ba6670f88 --report local/review-release-001/result.json
   ```

   Enter credentials at the private prompts and press X when asked. Zero seconds
   means one complete concurrent binary/ASCII round, not zero transfers. The
   client checks integrity, cancellation, QUIT and directory/file operations.
   Recovery is intentionally NOT_RUN. Use a fresh report path for any retry.
3. After PASS, use START for clean shutdown. Confirm normal boot still works,
   shut down normally and remount at `/Volumes/Depth`. Leave the test directory
   for SD readback. Report completion; collect the log and restore the original
   firmware directory once NAND-source evidence is captured.

**Pass / failure checkpoints:** Correct release identity, confirmed NAND firmware
source, client PASS/hash checks, retained sentinel SD readback, clean teardown and
normal boot. If startup has not reached readiness after roughly one minute,
record the stage/result and use START; this is an observation checkpoint, not a
new runtime timeout. Preserve logs/report and any failed fixtures. Report an
unresponsive exit separately; never cut power during writes. No A log save needed.

**Restore / rollback:** After the console is safely shut down and the SD mounted,
rename only the temporary backup directory above to its original name, refusing
if the original name already exists. Verify the four restored files against the
saved reference fingerprints. Then either retained debug payload can use the SD
override again. Do not overwrite another directory, delete blobs or change
boot.firm. This restoration is complete; see the receipt above.

**Requested results:** Displayed build ID; direct cold-launch and normal-boot
confirmation; NAND loading stage/result; client report; START shutdown result;
remounted SD availability. Raw logs/private values stay outside Git. Associate the
runner's internal RELIABILITY-002 report with this request and its release build ID.

**Limits:** One release smoke run does not establish a long soak, legacy-network
coverage, all NAND/title versions or worst-case filesystem timing. The debug AP
recovery result remains scoped to debug. Existing key files stay in place, so this
is not a boot-initialized-keys-only experiment.
