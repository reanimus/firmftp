# CLIENT-COMPAT-002-DIAG — HARDWARE_PENDING

**Test ID / milestone:** CLIENT-COMPAT-002-DIAG; one cold launch, compatibility
failure isolation. Reboot-resume testing is paused.

**Question or hypothesis:** Which setup command returned a temporary FTP error,
and does the console report an SD log failure? The preceding report's `connect`
label also covered login, FEAT and MKD; no current-build log was found after remount.

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `139ac9aa3e8b2158acd2869ff3188a9fd0235bc08963033c95094cb4c773a859`.
Build-input SHA-256 `747a04ffb0e7c9e40ad4b07a0e7d0e249f2aba7b1291b017c667d4053d0bf026`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 402432 /
`2f1a6cad03424a273249339c9299109c1c32297ff0f8403014b8fc53e99593d0`.

**Host diagnostic change:** Working-tree `tools/compatibility_extras_client.py`
SHA-256 `76756a069ffaee9a4b866059c2b67da0ff8f7cddaa92fbbf9ea5230dfdee89a7`.
Two reporting tests and nine host compatibility tests PASS; use this script,
not the older copy in the immutable bundle. Native source/artifact unchanged.

**Build mode / embedded build ID:** debug / `firmftp-debug-747a04ffb0e7`.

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



**Changed since last known-good build:** File log preserves UTF-8; screen keeps
bitmap fallback. MFMT sets UTC modification times with FAT rounding and write
locks. Virtual paths allow 1,023 UTF-8 bytes and leaves allow 255 UTF-16 units.
Optional `upload_mode=direct` retains interrupted uploads under the requested
name and syncs every five seconds; omitted/default `staged` preserves the prior
replacement behavior. Direct overwrites can leave partial contents. No radio,
security or clock-source changes; the operator already synchronized RTC to UTC.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Fully power
off, then launch through Luma without HOME Menu, for this launch.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
Keep AP and host interface stable; no outage test is requested.

**Exact SD files and destinations (no secrets):**
- Distinct payload `sd:/luma/payloads/firmftp-debug-747a04ffb0e7.firm`.
- Existing firmware and `sd:/3ds/firmftp/firmftp.ini`.
- Set `upload_mode=direct` for UPLOAD-RESUME-001, `allow_writes=1`, `log_file=1`
  and `log_level=info`. Keep existing credentials/root and Pacific offset `-420`.
- Clients create only their unique `firmftp-compat2-<id>` and
  `firmftp-resume-<id>` directories under the configured FTP root.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN and
local X unlock after each launch. Test clients write only disposable directories;
normal rotating logs continue. Direct mode changes existing files in place, so
use only test files during this test. No recursive deletion, card-fill, sudden
power cut, bootloader changes or AP restart.

**Numbered launch and client-test steps:**
1. Safely eject the SD. Launch the same identified build from full power-off,
   directly through Luma without HOME Menu. Wait for FTP ready and press X;
   confirm the local write unlock is accepted in direct mode.
2. Observe the top-screen File log status. If it says FAILED, record the
   `log file` error text/result (use Up to scroll if needed).
3. From `/Users/animus/Developer/3ds-ftp-firm`, run:
   `python3 tools/compatibility_extras_client.py --report local/client-compat-002/retry-1.json`
   Enter address and credentials at its prompts. This updated host script reports
   setup stage and numeric FTP reply on failure; the FIRM is unchanged.
4. Stop after this client finishes. On failure, retain the disposable directory
   and capture the visible error lines. Do not run the reboot-resume client yet.
5. Press START for safe shutdown, then remount the SD and return the result.
   Report whether shutdown and normal boot worked. Logs save automatically.

**Expected on-screen stage sequence and pass condition:** Config/radio/security,
DHCP, FTP ready with address, then accepted X unlock. The client either passes all
compatibility checks or yields the precise failing stage/reply for investigation.
A captured failure is diagnostic evidence, not a compatibility pass.

**Timeout/failure checkpoints and what to photograph or save:** Startup is
cancellable with START; client socket deadlines are 60 seconds. Preserve the fresh
report. If File log is FAILED, capture its error/result from the screen before
shutdown; RAM scrollback does not survive reboot. No AP outage is requested.

**Safe exit, recovery, and rollback steps:** START drains jobs, closes/syncs files
and powers off. Reconnect and reboot relock writes. Restore `upload_mode=staged`
if desired. Before rolling back to the older payload, remove the new
`upload_mode` key from the INI; that build rejects unknown settings. Known-good bundle `dist/firmftp-debug-0ddc9f60694a` remains available;
its SHA-256 is `9e92e200b12b978366743b672e3a783548f64b220436c01c4791cc13515192d0`.
Use the deployment helper with explicit SD root; preserve normal `boot.firm`.

**Requested result fields:** Displayed build ID, cold-launch confirmation,
`retry-1.json`, File log status/error, private log paths, shutdown and normal-boot
results. Existing console/AP details are reused. Upload persistence remains pending.
