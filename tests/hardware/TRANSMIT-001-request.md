# TRANSMIT-001 — HARDWARE_PENDING

**Test ID / milestone:** TRANSMIT-001; independent ordinary-client compatibility.

**Question or hypothesis:** Does Transmit's normal UI interoperate with browsing,
recursive directory transfers, binary/empty/Unicode files, overwrites, timestamps,
rename/move and cancellation/resume? Agent drives Transmit; operator runs console.

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `62f2648693376dda1befc59ad7fdda0bd7150657a693e852ffde8a61c4e6a563`.
Build-input SHA-256 `b355cb031ab2068c6865f19cf98871195eb9c5cb351ad65a9111e2ef62a6217f`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 402432 /
`f46738be5d0080dee36ea2e933ead266dd0053d53b5d7f6f85c277c42f9f0f39`.

**Build mode / embedded build ID:** debug / `firmftp-debug-b355cb031ab2`.

**Dependencies / expected firmware profile and hashes:** open_agb_firm
401c3dff900f658d3edf77ababcfaf5dca54a0a8; libn3ds
ccbb6a94d60bea2e6a1901263251636b192bad3f; FatFs
1cb54bc00235c93b33c76b0de4267bc10015562d; TinyCrypt SHA-256
cf24c907a61c01bc2c4e1ee0ae24457c27a840a2; MbedTLS 3.6.5 SHA-1/AES-128/CTR_DRBG from
Android3DS 3227b806deb5bd1a3ba1a03fb4fc94a5bab23162, Apache-2.0 choice;
lwIP 2.2.1 commit77dcd25a72509eb83f72b033d219b1d40cd8eb95, BSD-3-Clause,
NO_SYS=1 raw API, IPv4/UDP/DHCP/ARP/ACD/ICMP/TCP. Calico/Linux are protocol references. Linked hostap/wpa_supplicant
9c6ac75f731cf64f7b91af95325caa1a49f9676e is BSD-3-Clause. Imported-file hashes, notices,
compiler/linker/packager identities and native CPU/ABI/map checks accompany the bundle.

Runtime profile **ar6014-nwm-11264**: SDIO0271:0201, chip0d000001,
BMI2300006f/type2, WMI230000eb/fields2/3/PHY2. Existing user-provided runtime files
under `sd:/3ds/firmftp/firmware/ar6014-nwm-11264/` remain required:

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| database.bin | 488 | 58da8ad2fea337e962d372f63fba639ec4b2bc9c6d5d812e00fa920304d59e03 |
| main_type4.bin | 42475 | 99eefbd87d843bef410f954c97eb9d1ec15d60aa2baf680849b12a33bf33d70b |
| stub_code.bin | 790 | c9605f17190be86b6a7aa54cc474b05992b3a91f9ea9801d4e2cf54827fa17ea |
| stub_data.bin | 56 | 3487dcfde4fc771a7a5daa2ad8a3ff345b66bf048eb4e661cfa82d070c6d2d5d |


Default Linux 6x10 font from the pinned libn3ds snapshot, unchanged; provenance
hashes are in libraries/libn3ds.upstream.json. No separate font dependency.



**Changed since last known-good build:** None. Same hardware-tested FIRM.
Only deterministic host fixtures and this request are new; no build/deployment.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Launch
b355cb031ab2, wait for FTP ready, press X for direct-mode write unlock.

**AP/security/channel settings needed:** Existing Omada EAP660 WPA2-CCMP 2.4 GHz;
keep host interface/AP stable. No outage or prolonged soak requested.

**Exact SD files and destinations:** Existing payload, configuration and firmware.
All new files stay within FTP `/firmftp-transmit-1069f17ddd3b/`. No unrelated SD paths are modified.
Host fixtures/downloads: `local/transmit-001/firmftp-transmit-1069f17ddd3b`.

**Preconditions and permitted writes:** Backed-up/spare SD; trusted LAN; existing
FTP credentials entered privately in Transmit Quick Connect (FTP, port 2121).
Direct uploads enabled and locally unlocked. Only this unique disposable folder
may be uploaded/replaced/renamed; test fixtures remain available locally.

**Numbered launch and client-test steps:**
1. Operator launches/unlocks and connects Transmit; agent takes over its UI.
2. Upload the named fixture directory, inspect remote listing/Unicode/dates,
   download into the empty host downloads folder and compare SHA-256.
3. Exercise a shorter replacement via the ordinary overwrite dialog; download
   it separately and compare hash/size. Exercise rename/move in this test folder.
4. Upload the separate 32 MiB resume.bin, cancel while active, then use Transmit's
   resume workflow if offered. Download completed file and compare SHA-256.
5. Record unsupported/refused UI features and exact client behavior. Retain test
   fixtures if needed for diagnosis; any cleanup is limited to exact test paths.
6. Disconnect Transmit; operator presses START and remounts SD for console logs.

**Expected on-screen stage sequence and pass condition:** FTP ready, accepted
local unlock; ordinary UI operations succeed, download hashes match, shorter
replacement has no stale tail, and resume preserves complete-file contents.
Mark unavailable/unrun operations separately; do not infer UI support from host tests.

**Timeout/failure checkpoints and what to photograph or save:** Stop on a storage
error or mismatch, retain disposable data and record dialog/operation. A cancelled
transfer is expected during the resume check. Do not cut power or remove SD while
writing. No public screenshots of credentials, address or unrelated directory data.

**Safe exit, recovery, and rollback steps:** Disconnect, then START for safe
shutdown. No native changes; immutable known-good bundle remains available.

**Requested result fields:** Transmit/macOS versions, exact build, UI observations,
round-trip SHA-256/byte counts, overwrite/resume behavior, log paths, normal-boot
and shutdown observations. Existing console/AP record reused.
