# WEP-DATA-STREAM-001 — HARDWARE_PENDING

**Test ID / milestone:** WEP-DATA-STREAM-001; WEP-128 data traffic retry.

**Question or hypothesis:** Does creating the radio's best-effort data stream
before installing the WEP key allow encrypted IP/FTP traffic? The prior run
associated and reached static-IP/FTP ready, but received no data frames.
A static address becoming ready does not demonstrate working encrypted traffic.

**Source revision / dirty-tree patch digest:** f1d9343acde125acb696b45551749d7294a9ecb4; dirty=True.
source.patch SHA-256 `6d766944993b57a32d79c1757b33b922367d45e05771b57295c89b6f9e29ef0a`.
Build-input SHA-256 `e49cf263fffc0699f124bfe53c745d9a9c6eba46e9dea7075a55af11be43a8c1`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 499200 /
`a1b9bea3325d0de28f2d445ea2038b9af6727322f644227c81e18bae2e63fafe`.

**Build mode / embedded build ID:** debug / `firmftp-debug-e49cf263fffc`.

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



**Changed since debug `5145d50dab1e`:** WEP now creates the same validated
64-byte native NWM best-effort stream as WPA, before key synchronization and
CONNECT. WPA retains its existing ordering. Host regression checks require this
step before WEP key/data traffic and reject a failed stream submission without
connecting or starting IP. Key bytes, authentication policy and IP settings are
unchanged. The omission is source-confirmed; its role in the physical failure
remains a hypothesis until this retry.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4.
Full power-off, then direct Luma chainload without visiting HOME Menu.

**AP/security/channel settings needed:** Existing FreshTomato WEP-128 test AP,
2.4 GHz, same LAN. AP Key 1 and firmftp slot 0 match (operator confirmed).
Preserve the current raw key and open-system authentication settings.

**Exact SD files and destinations:**
- `sd:/luma/payloads/firmftp-debug-e49cf263fffc.firm`.
- Existing `sd:/3ds/firmftp/firmftp.ini`, including WEP and static IP settings.
- Existing firmware/key files remain in place. No NAND changes.

**Preconditions and permitted writes:** Backed-up SD, trusted test LAN.
Deployment writes the named payload; configured logging may rotate logs. Browse
and retrieve a non-secret file only. No upload or local write unlock is required.

**Numbered launch and client-test steps:**
1. Deploy using `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-e49cf263fffc --sd-root /Volumes/Depth --reuse-config`.
   Eject normally, cold-launch the new payload and verify the displayed build ID.
2. Wait for association, IPv4 checking and FTP ready. Connect with Transmit using
   the configured address, port and credentials. If connection still fails after
   about a minute, use START and return the log; no prolonged wait is required.
3. Browse and download a non-secret file. With the current SD-root export, use
   `/luma/payloads/firmftp-debug-e49cf263fffc.firm`. Run `shasum -a 256` on the host download
   and compare with the FIRM hash above.
4. Press START for safe shutdown, check normal boot, then remount the SD for log
   inspection. Report connection/listing/download results and the hash outcome.

**Expected on-screen stage sequence and pass condition:** Association,
STATIC IP CHECK/READY, FTP SERVING; successful listing and verified download.
WEP has no EAPOL handshake. Association/key submission alone is not a pass.

**Timeout/failure checkpoints and what to photograph or save:** Build ID,
last stage/result and any error. Existing file logging captures diagnostic
counters on exit. No credentials, raw configuration save or firmware dump needed.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts. Eject
normally; never remove mounted media or cut power during writes. Prior bundles
remain on the host for verified redeployment. Restore a known-good WPA network
locally with `tools/configure_wifi.py` if needed.

**Requested result fields:** Build ID, association/FTP outcome, download hash,
safe shutdown and normal boot. No physical-console pass is claimed in advance.
