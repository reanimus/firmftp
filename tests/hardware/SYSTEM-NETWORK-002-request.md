# SYSTEM-NETWORK-002 — HARDWARE_PENDING

**Test ID / milestone:** SYSTEM-NETWORK-002; explicit INI override after the saved-network pass.

**Question or hypothesis:** Does the same payload use the restored explicit SSID
and static IP settings without reading saved network configuration from NAND?

**Source revision / dirty-tree patch digest:** f1d9343acde125acb696b45551749d7294a9ecb4; dirty=True.
source.patch SHA-256 `802231696fa02e8bb4e6bb1bc25e7f3d81d0df16bc00be1e3b15c937416f19dc`.
Build-input SHA-256 `4dc2e5b0d5e7d24ae6b6a6bb7db37c19db6134214e3e9a01aa1d834ccdc1780d`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 495104 /
`b7b2b5734bad19da41afbc61d82a215b08bf2d21ea85ba711bdbba9367295424`.

**Build mode / embedded build ID:** debug / `firmftp-debug-4dc2e5b0d5e7`.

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



**Changed since the preceding run:** No code or payload changes. The original
private INI is restored byte-for-byte; explicit SSID and static IPv4 are active.
Saved-network loading with paired DHCP passed SYSTEM-NETWORK-001. All 20 original
snapshotted files and the deployed payload have verified readback.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4; one full
power-off launch directly through Luma without visiting HOME Menu first.

**AP/security/channel settings needed:** Existing Omada EAP660 / 2.4 GHz WPA2-CCMP.
No AP changes or outage required.

**Exact SD files and destinations:** Already prepared:
`sd:/luma/payloads/firmftp-debug-4dc2e5b0d5e7.firm` and restored private
`sd:/3ds/firmftp/firmftp.ini`. Firmware/key paths and logging settings are unchanged.
No further edits, deployment or write unlock are needed.

**Preconditions and permitted writes:** Existing backed-up SD and trusted LAN.
Configured file logs may be written; this check needs only FTP browsing/download.
No NAND writes, bootloader changes or test uploads.

**Numbered launch and client-test steps:**
1. Eject normally. From full power-off, launch `firmftp-debug-4dc2e5b0d5e7` through
   Luma and check the displayed ID.
2. Expect ordinary scanning/connection, static-address checking, then FTP ready at
   the original configured address. There should be no "Loaded ... saved network(s)
   from NAND" or "Connecting using saved network slot ..." messages.
3. Connect Transmit to the displayed address and existing port/credentials. Browse
   a directory; optionally download the same non-secret file and compare it.
4. Press START for safe shutdown, confirm normal boot still works, and remount
   the SD at `/Volumes/Depth` for log collection. Report any failure and its result.

**Expected on-screen stage sequence and pass condition:** Firmware source,
scanning/connection, STATIC IP CHECK, FTP ready with the original configured IP.
No SYSTEM NETWORKS stage or saved-profile messages. FTP browsing succeeds.

**Timeout/failure checkpoints and what to photograph or save:** If it has not
reached FTP ready after about a minute, record the last stage and numeric result
and exit with START. There is no total retry timeout. Do not share credentials or
raw NAND data. If needed, logs can be collected after safe shutdown/remount.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts. The
original INI is already restored, so the old known-good payload remains usable.
Do not remove mounted media or cut power during writes.

**Requested result fields:** Displayed ID, startup/static address match, absence
of saved-network messages, FTP browsing/download comparison if performed,
START shutdown, normal boot and any stage/error. Private addresses are not needed.

[Saved-network result](tests/hardware/SYSTEM-NETWORK-001-result.json) ·
[Preparation receipt](tests/hardware/SYSTEM-NETWORK-002-preparation.json)
