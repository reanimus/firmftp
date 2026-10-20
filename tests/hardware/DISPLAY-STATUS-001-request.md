# DISPLAY-STATUS-001 — HARDWARE_PENDING

**Test ID / milestone:** DISPLAY-STATUS-001; remove stale startup status.

**Question or hypothesis:** Does the bottom screen show the live FTP status
without the obsolete FTP OFF / Writes OFF / Root pending config startup line?

**Source revision / dirty-tree patch digest:** f1d9343acde125acb696b45551749d7294a9ecb4; dirty=True.
source.patch SHA-256 `f0449015eab9429e54ccb401a1383b3e184bfd950477983b4e3287d1a391552d`.
Build-input SHA-256 `b9ef070e38eeb2c44575fbcdd9cef61edb68c486e8e2f45c31d31399f5a09e70`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 495104 /
`708bfa1c5f36200c9ce74f5c9316230c8e76954c057182e3ed7c6d802114a12c`.

**Build mode / embedded build ID:** debug / `firmftp-debug-b9ef070e38ee`.

**Dependencies / expected firmware profile and hashes:**  open_agb_firm
401c3dff900f658d3edf77ababcfaf5dca54a0a8; libn3ds
ccbb6a94d60bea2e6a1901263251636b192bad3f; FatFs
1cb54bc00235c93b33c76b0de4267bc10015562d; TinyCrypt SHA-256
cf24c907a61c01bc2c4e1ee0ae24457c27a840a2; MbedTLS 3.6.5 SHA-1/AES-128/CTR_DRBG at official commit
e185d7fd85499c8ce5ca2a54f5cf8fe7dbe3f8df, Apache-2.0 choice;
lwIP 2.2.1 commit77dcd25a72509eb83f72b033d219b1d40cd8eb95, BSD-3-Clause,
NO_SYS=1 raw API, IPv4/UDP/DHCP/ARP/ACD/ICMP/TCP. Calico/Linux are protocol references. Linked hostap/wpa_supplicant
9c6ac75f731cf64f7b91af95325caa1a49f9676e is BSD-3-Clause. Imported-file hashes, notices,
compiler/linker/packager identities and native CPU/ABI/map checks accompany the bundle.

Runtime profile **ar6014-nwm-11264**: SDIO0271:0201, chip0d000001,
BMI2300006f/type2, WMI230000eb/fields2/3/PHY2. NAND NWM is the default source;
explicit SD files under `sd:/3ds/firmftp/firmware/ar6014-nwm-11264/` override it.
Reference fingerprints (differences warn, not reject):

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| database.bin | 488 | 58da8ad2fea337e962d372f63fba639ec4b2bc9c6d5d812e00fa920304d59e03 |
| main_type4.bin | 42475 | 99eefbd87d843bef410f954c97eb9d1ec15d60aa2baf680849b12a33bf33d70b |
| stub_code.bin | 790 | c9605f17190be86b6a7aa54cc474b05992b3a91f9ea9801d4e2cf54827fa17ea |
| stub_data.bin | 56 | 3487dcfde4fc771a7a5daa2ad8a3ff345b66bf048eb4e661cfa82d070c6d2d5d |


NAND/AES/key database reference: GodMode9 f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2;
adapted AES sequence GPL-3.0, licenses/godmode9.txt. No keys or blobs bundled.

Default Linux 6x10 font from the pinned libn3ds snapshot, unchanged; provenance
hashes are in libraries/libn3ds.upstream.json. No separate font dependency.



**Changed since known-good debug `4dc2e5b0d5e7`:** Removed one unconditional
startup text line on bottom-screen row 5. Live status beginning at row 10 remains
unchanged. Saved-network and explicit-SSID checks passed on the preceding build.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Launch
from full power-off directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz;
no network changes required.

**Exact SD files and destinations:**
`sd:/luma/payloads/firmftp-debug-b9ef070e38ee.firm`; preserve the existing private
`sd:/3ds/firmftp/firmftp.ini`, firmware and keys without editing or moving them.
Deployment uses `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-b9ef070e38ee --sd-root /Volumes/Depth --reuse-config --keep-old`.

**Preconditions and permitted writes:** Backed-up SD, trusted LAN. Deployment
writes only the distinct payload. Runtime may write configured logs. No uploads,
NAND writes or bootloader changes required.

**Numbered launch and client-test steps:**
1. Eject normally and cold-launch `firmftp-debug-b9ef070e38ee`. Confirm the build ID.
2. Wait for FTP ready. Confirm the obsolete startup line is absent and the live
   FTP/root/write status is shown. Optionally press X and check the live Writes
   field changes to ON; no upload is needed.
3. Connect Transmit with the existing address, port and credentials; browse.
4. Press START for safe shutdown, confirm normal boot works, and remount the SD.

**Expected on-screen stage sequence and pass condition:** Scanning/connecting,
STATIC IP CHECK with the current INI, FTP SERVING. The stale startup line never
appears; the live FTP/root/write status remains readable and browsing succeeds.

**Timeout/failure checkpoints and what to photograph or save:** If service is not
ready after about a minute, record stage/result and use START. Connection retries
have no total timeout. Report remaining stale text or display corruption. Do not
share credentials; logs can be collected privately after shutdown/remount.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts. Do not
cut power or remove media during writes. The preceding `4dc2e5b0d5e7` payload is
retained for rollback with the unchanged INI.

**Requested result fields:** Build ID, absence of stale line, live status and
optional write-unlock display, browsing result, START shutdown, normal boot, errors.
