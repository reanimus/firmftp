# TKIP-KEY-ORDER-001 — HARDWARE_PENDING

**Test ID / milestone:** TKIP-KEY-ORDER-001; WPA1/TKIP connection retry.

**Question or hypothesis:** Does preserving upstream station-order TKIP MIC keys
allow the encrypted group-key exchange and ordinary FTP traffic to complete?
The previous build sent M4 and installed the pairwise key, but received firmware
MIC-error events on both attempts before receiving a group key.

**Source revision / dirty-tree patch digest:** f1d9343acde125acb696b45551749d7294a9ecb4; dirty=True.
source.patch SHA-256 `4dc3149fcda69424d4532878a8d7a50c615bcfa3dece42527afe8c3a684bfe05`.
Build-input SHA-256 `5145d50dab1e4ffe34294989087a24971af3dba32a09f459104887c188b2b10a`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 499200 /
`81ce9ea7b7bc53bc1054402fe437c6855543b4694456c95a9ce279bc9656b6b3`.

**Build mode / embedded build ID:** debug / `firmftp-debug-5145d50dab1e`.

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



**Changed since debug `4e4bd03d3db6`:** Removed an incorrect second swap of
TKIP transmit/receive MIC keys in the local driver adapter. Upstream supplicant
already supplies TK/station-Tx-MIC/station-Rx-MIC, the order expected by the radio.
Regression checks cover initial PTK, GTK and GTK renewal for WPA1 and WPA2 TKIP.
CCMP/WEP key layouts and the MIC-failure reconnect hold remain unchanged.
The host-only interactive Wi-Fi configuration helper is also included.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4.
Full power-off, then direct Luma chainload without visiting HOME Menu.

**AP/security/channel settings needed:** The already prepared 2.4 GHz
WPA1-Personal/TKIP test network, on the same LAN. Preserve its existing settings.
No packet capture, outage, AP rekey-interval change or credential dump is required.
WPA1/AES and WEP testing follows separately after this issue is resolved.

**Exact SD files and destinations:**
- `sd:/luma/payloads/firmftp-debug-5145d50dab1e.firm`.
- Existing `sd:/3ds/firmftp/firmftp.ini`, with the current explicit WPA1/TKIP
  SSID/passphrase and paired static IPv4 settings unchanged. No secrets in reports.
- Existing firmware/key files remain in place. No NAND changes.

**Preconditions and permitted writes:** Backed-up SD, trusted LAN. Deployment
writes the named payload; configured file logging may rotate logs. Browse and
retrieve only a non-secret file. No upload, NAND write or bootloader change.

**Numbered launch and client-test steps:**
1. Build `5145d50dab1e` is already deployed and readback-verified, with the
   WPA1/TKIP INI unchanged. Eject normally and cold-launch it. Verify the build ID.
2. Verify `Connecting with WPA1/TKIP`, then IPv4 checking and FTP ready. If a TKIP
   integrity warning recurs, use START and return that log; do not wait through
   additional 60-second holds solely for this test. Otherwise allow about a minute
   before reporting another failure stage/result.
3. Connect using the existing FTP credentials, browse, and download a non-secret
   file. With the current SD-root export, the new payload under `/luma/payloads/`
   is a convenient test file. Check the host download with `shasum -a 256` against
   the FIRM hash above. Do not request a write unlock for this read-only check.
4. START for safe shutdown, check normal boot, then remount the SD for private log
   inspection. A log with key_mask=3, completed group reply, FTP service and a
   matching download hash establishes the requested scope. Later rekey still
   requires separate evidence; no prolonged waiting is required here.

**Expected on-screen stage sequence and pass condition:** Association, EAPOL,
WPA KEYS VERIFIED, STATIC IP CHECK/READY, FTP SERVING. No MIC-error warning;
FTP listing and verified download succeed. New cipher compatibility remains
pending until the physical test passes.

**Timeout/failure checkpoints and what to photograph or save:** Record build ID,
last stage/result and whether the first MIC-error warning recurs. File logging
is already enabled. No keys, SSIDs, raw config save or new firmware dump needed.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts. Eject
normally; never remove mounted media or cut power during writes. Prior archives
remain on the host. For the known-good WPA2/AES baseline, restore that network
locally with `tools/configure_wifi.py` and redeploy the matching prior bundle.

**Requested result fields:** Build ID, AP model/mode, connection outcome,
listing/download SHA-256, any MIC warning, safe shutdown and normal boot.
