# CLIENT-COMPAT-002 / UPLOAD-RESUME-001 — HARDWARE_PENDING

**Test ID / milestone:** CLIENT-COMPAT-002 (UTF-8 log, MFMT, long names/paths),
UPLOAD-RESUME-001 (direct upload across shutdown/reboot); two cold launches.

**Question or hypothesis:** Do the native UTF-8 file log, timestamp setter and
larger path buffers work, and does a direct upload retain its exact prefix through
safe shutdown/reboot for ordinary SIZE/REST/STOR continuation?

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `139ac9aa3e8b2158acd2869ff3188a9fd0235bc08963033c95094cb4c773a859`.
Build-input SHA-256 `747a04ffb0e7c9e40ad4b07a0e7d0e249f2aba7b1291b017c667d4053d0bf026`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 402432 /
`2f1a6cad03424a273249339c9299109c1c32297ff0f8403014b8fc53e99593d0`.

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
off, then launch through Luma without HOME Menu, on both launches.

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
1. Launch the identified build cold. Wait for FTP ready and use X to unlock.
2. Run `python3 tools/compatibility_extras_client.py --report local/client-compat-002/result.json`.
   It tests UTF-8, MFMT/MDTM/MLST/MLSD, deep paths, a full 765-byte UTF-8 leaf,
   readback SHA-256 and cleanup. All checks must pass.
3. Run `python3 tools/upload_resume_client.py --report local/upload-resume-001/prepare.json`.
   It deliberately disconnects one disposable upload and verifies the retained
   prefix. A PASS is phase-one evidence only.
4. Use START for safe shutdown. Cold-launch the SAME payload and unlock with X.
5. Run `python3 tools/upload_resume_client.py --resume-from local/upload-resume-001/prepare.json --report local/upload-resume-001/resume.json`.
   It checks the old prefix, queries SIZE, resumes with REST/STOR, verifies the
   complete SHA-256 and removes only its known file/directory.
6. Use START, confirm shutdown, normal boot and remount the SD. Return the three
   reports and rotating logs. Keep logs private: they contain network addresses
   and paths. Check that `café 日本語 😀.bin` appears intact in the file log;
   the screen may show `?` for non-ASCII bytes.

All clients prompt privately for address/credentials; `--port` supports a custom
FTP port. Each report destination must be new. Do not paste passwords into commands.

**Expected on-screen stage sequence and pass condition:** Config/radio/security,
DHCP, then FTP ready with address. INFO shows clients/transfers/metadata operations.
X reports local write unlock with the upload mode. Both clients report PASS;
phase-two prefix and final file hashes match. No exception or storage ERROR.

**Timeout/failure checkpoints and what to photograph or save:** Startup remains
cancellable with START. Client commands have 60-second socket deadlines. If a
client fails, retain its report/directory and logs; record build/stage/error.
Do not repeatedly overwrite the failure or remove a mounted card during a write.

**Safe exit, recovery, and rollback steps:** START drains jobs, closes/syncs files
and powers off. Reconnect and reboot relock writes. Restore `upload_mode=staged`
if desired. Before rolling back to the older payload, remove the new
`upload_mode` key from the INI; that build rejects unknown settings. Known-good bundle `dist/firmftp-debug-0ddc9f60694a` remains available;
its SHA-256 is `9e92e200b12b978366743b672e3a783548f64b220436c01c4791cc13515192d0`.
Use the deployment helper with explicit SD root; preserve normal `boot.firm`.

**Requested result fields:** Displayed build ID, both cold-launch procedures,
three client reports, private log paths, UTF-8 file-log observation, shutdown and
normal-boot results. Reuse the existing model/AP record. A host restart/remount is
HOST_TESTED only; actual console reboot persistence remains HARDWARE_PENDING.
