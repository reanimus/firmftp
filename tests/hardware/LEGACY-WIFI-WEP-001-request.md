# LEGACY-WIFI-WEP-001 — HARDWARE_PENDING

**Test ID / milestone:** LEGACY-WIFI-WEP-001; WEP-128 connection and FTP.

**Question or hypothesis:** Does the prepared WEP-128 network associate with the
configured static key and carry IPv4/FTP traffic? WPA1/TKIP and WPA1/AES initial
connection and FTP now pass on this same payload. WEP has no EAPOL handshake;
association alone does not establish that its key is correct.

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



**Changed since last known-good build:** No binary change. Select the prepared
WEP-128 network with the interactive INI helper. Preserve same-LAN static IPv4,
FTP and logging settings. Current deployed build remains `5145d50dab1e`.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Full power-off,
then direct Luma chainload without visiting HOME Menu.

**AP/security/channel settings needed:** Prepared 2.4 GHz WEP-128 network
on the same LAN. Enter its actual 13-byte key (13 ASCII characters or 26 hex
digits), not a vendor-specific key-generation passphrase. Select the AP key slot
and authentication mode: default slot 0 (often labelled key 1 by APs) and
open-system authentication with WEP encryption. Use shared only if the AP requires
it. No AP outage is needed. AP model can be recorded when convenient.

**Exact SD files and destinations:** Existing
`sd:/luma/payloads/firmftp-debug-5145d50dab1e.firm` and
`sd:/3ds/firmftp/firmftp.ini`. No redeployment or firmware/key-file change required.

**Preconditions and permitted writes:** Configuration helper replaces Wi-Fi fields
only; file logging may rotate logs. FTP stays read-only for this check. No NAND,
bootloader or unrelated SD changes. Enter credentials locally, not in reports.

**Numbered launch and client-test steps:**
1. With the SD mounted, run from the repository root:
   `python3 tools/configure_wifi.py --sd-root /Volumes/Depth --security wep`.
   Enter that network's name and key at the hidden prompts. Select ASCII or hex
   input, the matching key slot, and open/shared authentication.
2. Eject normally, cold-launch build `5145d50dab1e`, and verify
   `Connecting with WEP`, IPv4 readiness and FTP ready.
3. Connect using the existing FTP client/credentials, browse and download a
   non-secret file. The current payload under `/luma/payloads/` is suitable;
   use `shasum -a 256` on the download and compare with the FIRM hash above.
4. START for safe shutdown, confirm normal boot if possible, and remount the SD
   for log inspection. Report success or the last stage/result. Do not change
   modes mid-run.

**Expected on-screen stage sequence and pass condition:** Association, STATIC IP CHECK/READY
and FTP SERVING; there is no WPA key exchange. Browsing and a matching download
hash confirm traffic. Static IP readiness alone does not prove the WEP key works;
successful bidirectional FTP traffic is essential.

**Timeout/failure checkpoints:** If FTP is not ready after about a minute, note
stage/result, use START and return the log. No need to wait through repeated
failures. If static IP reaches ready but FTP cannot connect, report that distinction.
Keep raw logs private; no credential or NAND dump is needed.

**Safe exit, recovery and rollback:** START drains/syncs/unmounts. Eject normally;
never remove mounted media or cut power during writes. To return to the working
TKIP network, rerun the helper with `--security wpa-tkip` and its credentials.
Host bundles remain available for binary rollback.

**Requested result fields:** Build ID, selected security mode, connection/FTP
result, download hash when checked, safe shutdown and normal boot; AP model if known.
