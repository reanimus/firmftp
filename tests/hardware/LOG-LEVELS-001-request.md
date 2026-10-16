# LOG-LEVELS-001 — HARDWARE_PENDING

**Test ID / milestone:** LOG-LEVELS-001; independent display/file thresholds.

**Question or hypothesis:** Can file logging retain DEBUG events and exit details
while INFO display history stays readable, scrollable and free of file-only events?

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `328b76a975ce1bb85d2df5e5b8d80f78cb597737c8f6a125f86e1658fe8e2b37`.
Build-input SHA-256 `b7166b1b6a07f057410d21fd042243b10133f1db8b574106086fc66f2e9d1788`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 406528 /
`229e829e9cd62babb576d4d4777e26239300dc361e0ee839c029ca690a3cd883`.

**Build mode / embedded build ID:** debug / `firmftp-debug-b7166b1b6a07`.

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



**Changed since last known-good build:** Since 2373ac09d50e: log_display_level and
log_file_level override the shared log_level fallback independently of INI order.
File-only records bypass screen history and redraws. Exit diagnostics consider
both active outputs; early retained boot entries replay using the file threshold.
The top header shows both levels. Manual L+R still deliberately bypasses both
filters. FTP, radio and filesystem ownership are unchanged.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4; full power
off, launch directly through Luma without HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
Keep AP and host network interface stable. No outage or prolonged soak.

**Exact SD files and destinations (no secrets):**
- `sd:/luma/payloads/firmftp-debug-b7166b1b6a07.firm` from the matching bundle.
- Existing validated firmware and `sd:/3ds/firmftp/firmftp.ini`.
- Set `log_file=1`, `log_level=info`, `log_display_level=info`, `log_file_level=debug`.
  Preserve credentials, root, upload mode, session count and rotation settings.
  Do not duplicate any setting. Specific levels override log_level in either order.

**Preconditions and permitted writes:** Backed-up/spare SD and trusted LAN.
No FTP writes or local write unlock needed; only normal rotating logs are written.
No recursive deletion, card-fill or intentional power interruption.

**Numbered launch and client-test steps:**
1. Deploy the compiled bundle while the card is mounted:
   `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-b7166b1b6a07 --sd-root /Volumes/Depth --reuse-config`
   Apply the settings above, safely eject, then cold-launch the identified build.
2. Wait for FTP ready. Top header should show Display INFO and File DEBUG on.
   Ordinary screen records should contain only I/W/E, with no D records.
3. Connect with Transmit using the existing credentials and port. Browse a folder.
   Scroll up/down on the console, then Right to return live. Screen should remain
   responsive and show high-level connection activity, without low-level listings
   or socket/debug details displacing that history. Do not press L+R for this check:
   a manual snapshot intentionally displays DEBUG even at a quiet threshold.
4. Disconnect the client, press START, confirm safe shutdown and normal boot,
   then remount SD at /Volumes/Depth for log collection.

**Expected on-screen stage sequence and pass condition:** Config/radio/security,
DHCP, FTP ready; INFO activity and normal scrolling. The file contains matching
INFO activity plus DEBUG state/socket records and shutdown detailed diagnostics.
It must not require L+R to capture DEBUG exit details. No file logging failure.
Config precedence, reversed threshold pairs, disabled/failed file output, huge
file-only records and manual/exit filtering have host coverage.

**Timeout/failure checkpoints and what to photograph or save:** If startup fails,
record build/stage/result. If file logging reports FAILED, stop and retain all
logs. START remains available while seeking Wi-Fi. Do not remove the card while
powered on or during writes. A screen photo is only needed for an unexpected
level, missing text or failure; otherwise a description is sufficient.

**Safe exit, recovery, and rollback steps:** START drains storage and shuts down.
Known-good bundle `dist/firmftp-debug-2373ac09d50e` remains available; payload
SHA-256 `d3d2ea53141be9143545cd38cce391187ea3eca73364984e27d6766f8021c490`.
Before using that older build, remove log_display_level and log_file_level from
INI: older parsers reject unknown keys. Keep log_level=info and other settings.
Preserve boot.firm and unrelated payloads/files.

**Requested result fields:** Displayed build ID, cold-launch confirmation, header
levels, whether DEBUG appeared without L+R, scrolling behavior, console log,
shutdown and normal-boot observations. Reuse existing console/loader/AP record.
Native behavior remains HARDWARE_PENDING until run.
