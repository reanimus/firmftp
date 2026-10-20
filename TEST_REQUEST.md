# WEP-KEY-LIFETIME-001 — scoped HARDWARE_PASS

**Result:** The returned build log confirms login/listings, a 561,636-byte download, zero target decryption errors and clean teardown. No independent host hash was supplied. [Sanitized result](tests/hardware/WEP-KEY-LIFETIME-001-result.json). The request below is retained for provenance; no repeat is requested.

**Test ID / milestone:** WEP-KEY-LIFETIME-001; retained WEP credentials through startup cleanup.

**Question or hypothesis:** Does preserving the configured WEP key until the
radio key command is built restore traffic? Source inspection found that startup
and reconnect erased the INI key before the later auth initialization read it.
The preceding build therefore queued zero bytes as the WEP key. Its 14 valid
target reports included 360 decryption errors and no host data frames. This
candidate fixes that definite handoff bug; hardware connectivity remains pending.

**Source revision / dirty-tree patch digest:** f1d9343acde125acb696b45551749d7294a9ecb4; dirty=True.
source.patch SHA-256 `503a8642d2ecb5e2e2359e8c7460c4369c9a8895908732e8930237a7cea72120`.
Build-input SHA-256 `e164b29ab0603c36a92e8c546483a150e117db1e49ff07d5afd64ae35c9f8539`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 499200 /
`6c4fe78767b73bcf5d2d9b9f8a3c45216045ad524563763eb5e683259308e7db`.

**Build mode / embedded build ID:** debug / `firmftp-debug-e164b29ab060`.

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



**Changed since debug `1b88f487d6e0`:** Copy WEP key bytes into retained private
credential material before erasing the INI secrets. Both explicit and saved
networks use that material; auth copies the key into its pending action before
material is erased. No on-wire ordering, slot, SYNC, stream or IP changes.
Host coverage follows parsing, preparation, config erasure and delayed key
submission on initial/reloaded synthetic credentials, plus error/cancel cleanup.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4.
Full power-off, then direct Luma chainload without visiting HOME Menu.

**AP/security/channel settings needed:** Existing FreshTomato WEP-128 test AP,
2.4 GHz, same LAN. Keep AP Key 1 / firmftp slot 0 and the current raw key,
open-system authentication and static IP settings.

**Exact SD files and destinations:**
- `sd:/luma/payloads/firmftp-debug-e164b29ab060.firm`.
- Existing `sd:/3ds/firmftp/firmftp.ini`, firmware and AES key files unchanged.
- File logging must include DEBUG diagnostics (`log_file_level=debug`, or the
  legacy `log_level=debug` without a more specific override). No secret examples.

**Preconditions and permitted writes:** Backed-up SD, trusted test LAN.
Deployment writes the named payload; configured logging may rotate logs. No
upload or local write unlock is required. No NAND or persistent radio writes.

**Numbered launch and client-test steps:**
1. Deploy with `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-e164b29ab060 --sd-root /Volumes/Depth --reuse-config`.
   Eject normally, cold-launch and verify the displayed build ID.
2. Wait for FTP ready and attempt one Transmit connection to the displayed
   address with the existing port/credentials. Allow about 20 seconds at FTP
   ready, even if the client fails quickly, to collect several samples.
3. If it connects, browse/download a non-secret file. A download of `/luma/payloads/firmftp-debug-e164b29ab060.firm` can be
   checked with `shasum -a 256` against the FIRM hash above.
4. Press START for safe shutdown, then remount the SD for log inspection. No
   extra diagnostic button press is required. If START fails to respond, report
   that separately. Confirm normal boot still works when convenient.

**Expected on-screen stage sequence and pass condition:** Association,
KEY INSTALL, STATIC IP CHECK/READY, FTP SERVING. Successful client login/listing
and a hash-verified download establish a scoped traffic pass. Association or
FTP-ready alone does not. Expected diagnostics: one key command, zero SYNCs;
compare target error counters with host RX and actual client results.

**Timeout/failure checkpoints and what to photograph or save:** Build ID,
last stage/result, client outcome and `events.log` after START. No need to wait
longer than roughly one minute total or supply credentials/captures/firmware.
Look for `target_stats` and `target_tx_packets` in DEBUG exit diagnostics.
Zero reports means unavailable telemetry, not zero radio errors.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts. Eject
normally; never remove mounted media or cut power during writes. Previous bundles
remain on the host for verified redeployment. Restore a known-good WPA network
locally with `tools/configure_wifi.py` if needed.

**Requested result fields:** Build ID, client outcome, safe shutdown and normal
boot. The agent will extract sanitized target counters from the remounted SD.

**Deployment:** Verified payload is already at `/Volumes/Depth/luma/payloads/firmftp-debug-e164b29ab060.firm`. Private settings and nine retained snapshotted files are unchanged. The preceding project payload was removed after archive comparison; its verified rollback ZIP remains on the host. Start with normal SD ejection and cold launch.

**Subsequent WPA2 regression:** The regular network was retested on the same debug build using one NAND-saved WPA2 profile and DHCP; connection, FTP login/listings and clean teardown passed. [Result](tests/hardware/WPA2-RESTORE-001-result.json). This does not request a repeat or a new deployment.
