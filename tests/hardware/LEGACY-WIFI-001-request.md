# LEGACY-WIFI-001 — HARDWARE_PENDING

**Test ID / milestone:** LEGACY-WIFI-001; explicit legacy Wi-Fi modes.

**Question or hypothesis:** Does the known NWM radio profile associate and carry
FTP traffic using the explicitly configured WPA1/WEP modes, while preserving the
existing WPA2/AES path? Host tests do not establish native cipher compatibility.

**Source revision / dirty-tree patch digest:** f1d9343acde125acb696b45551749d7294a9ecb4; dirty=True.
source.patch SHA-256 `6031ec4ec232f75344f9d970ac89ea2b79480bc6b1789da44aa7d4a431787870`.
Build-input SHA-256 `4e4bd03d3db6163eecbd4e135770fadf1bb211ff45c5e03c383908c69f99b469`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 499200 /
`c7df42ede187ff8d5abacf4e0ad2cf319a43c16a26a5c2abf76293bfb9faef12`.

**Build mode / embedded build ID:** debug / `firmftp-debug-4e4bd03d3db6`.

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



**Changed since known-good debug `b9ef070e38ee`:** Explicit WPA1/TKIP, WPA1/AES,
WPA2/TKIP and static-WEP modes. Upstream supplicant still owns WPA negotiation,
crypto and rekey. Bounded legacy IE selection/key commands; WEP pre-association
key installation, open/shared authentication and IP gating. Host/native INI parity
and saved WPA mode selection; no implicit downgrade. TKIP integrity failures stop
traffic and impose a cancellable 60-second reconnect hold.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Cold-launch
through Luma without visiting HOME Menu. Previous SD payloads have been removed after exact archive matching. Host bundles
remain available for rollback.

**AP/security/channel settings needed:** Begin with the existing WPA2/AES network.
Then test one disposable legacy network at a time, using a supported 2.4 GHz AP.
Do not change the main network just for this check. Record the AP model/security
mode; other untested modes remain pending. No long outage or rekey interval change
is required. Existing WPA2/WPA3 mixed mode must still negotiate WPA2/AES.

**Exact SD files and destinations:**
- `sd:/luma/payloads/firmftp-debug-4e4bd03d3db6.firm`.
- Existing private `sd:/3ds/firmftp/firmftp.ini`; back it up off-card before edits.
- Keep firmware/key files in place. No NAND changes.
- WPA1: explicit SSID, `wifi_security=wpa-tkip` or `wpa-aes`, and exactly one
  `wifi_passphrase` or `wifi_pmk`. WPA2/TKIP uses `wifi_security=wpa2-tkip`.
- WEP: explicit SSID, `wifi_security=wep`, `wifi_wep_key_hex` (10/26/32 hex digits),
  optional `wifi_wep_key_index=0` (0..3), `wifi_wep_auth=open` or `shared`.
  Remove the WPA credential for WEP. Key slot 0 is often labelled key 1 by APs.
- Each explicit SSID uses its paired INI DHCP/static settings. Do not retain a
  static address that belongs to a different network. See config/firmftp.ini.defaults.

**Preconditions and permitted writes:** Backed-up SD, trusted LAN, disposable
legacy AP credentials. Deployment writes only the named payload; configured log
rotation may write logs. The initial check only browses/downloads a non-secret
file. No upload, NAND write, bootloader change, or key dump is required.

**Numbered launch and client-test steps:**
The WPA2/AES baseline has now reached FTP service, logged a successful login and
two transfers, and shut down orderly. Independent download hashes remain unreported.
The operator has prepared WPA1/TKIP, WPA1/AES and WEP-128 networks on the same LAN.
For each next run, configure exactly one with the local helper:
`python3 tools/configure_wifi.py --sd-root /Volumes/Depth --security wpa-tkip`
(then `wpa-aes`, then `wep` on later runs). Enter credentials only at its hidden
prompts. Existing static IPv4 settings remain appropriate to this same-LAN test.
WEP-128 takes a 13-character ASCII key or 26 hex digits, with slot/auth prompts.
No new payload is required. Test one mode and return its log before moving on.

1. Build `4e4bd03d3db6` is already deployed and readback-verified; the INI is unchanged.
   Eject normally. Launch once using unchanged WPA2/AES settings; verify the build
   ID, FTP ready, directory browsing and a download compared with its original.
2. START for safe shutdown. Preserve the original INI off-card and configure one
   available legacy test AP as above. Cold-launch again and record the mode shown
   in `Connecting with ...`, final stage/result and whether FTP becomes ready.
3. Browse and download/compare a non-secret file. If the AP naturally rekeys during
   use, retain the log; do not infer rekey success without evidence. WPA1 completes
   a separate initial group-key exchange; WEP skips EAPOL entirely.
4. START, confirm normal boot, remount SD for private log collection, and restore
   the original INI. Repeat other modes only when those APs are available.

**Expected on-screen stage sequence and pass condition:** Scanning, AP SELECT,
association, WPA keys (WPA only), DHCP/static readiness, FTP SERVING. The requested
mode matches the AP; directory browsing and compared download succeed. Nothing
in this request labels untested modes supported on hardware.

**Timeout/failure checkpoints and what to photograph or save:** If not ready in
about a minute, note build ID, stage/result and use START. Connection attempts
retry indefinitely but each operation has a deadline. A WEP wrong key can
associate and later fail IP readiness. Save logs privately; no credentials in reports.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts. Do not
remove mounted media or cut power during writes. Restore the original private
INI and redeploy the preceding payload if necessary:
`python3 tools/prepare_sd.py --bundle dist/firmftp-debug-b9ef070e38ee --sd-root /Volumes/Depth --reuse-config --keep-old`.
Its verified archive remains on the host; older payloads are no longer on the SD.

**Requested result fields:** Build ID; AP model and security/cipher/auth/key slot
(no SSID/key); startup stage/result; address acquisition; browse/download hash;
rekey evidence if present; clean shutdown and normal boot.
