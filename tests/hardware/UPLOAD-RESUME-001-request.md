# UPLOAD-RESUME-001 — HARDWARE_PENDING

**Test ID / milestone:** UPLOAD-RESUME-001; direct-upload persistence across reboot.

**Question or hypothesis:** Does an interrupted direct upload retain exactly the
same prefix after safe shutdown/cold launch, then complete correctly with SIZE,
REST and STOR? Extended compatibility now passes; no repeat of it is requested.

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `62f2648693376dda1befc59ad7fdda0bd7150657a693e852ffde8a61c4e6a563`.
Build-input SHA-256 `b355cb031ab2068c6865f19cf98871195eb9c5cb351ad65a9111e2ef62a6217f`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 402432 /
`f46738be5d0080dee36ea2e933ead266dd0053d53b5d7f6f85c277c42f9f0f39`.

**Build mode / embedded build ID:** debug / `firmftp-debug-b355cb031ab2`.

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



**Changed since last known-good build:** None since the successful compatibility
run on this exact artifact. Direct uploads, UTF-8 logging, long names and MFMT
passed that focused check. This test adds physical reboot-persistence evidence.
The older MKD failure remains unexplained and did not recur in the latest run.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4; fully power
off, then launch through Luma without HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
Keep AP and host interface stable; no outage test.

**Exact SD files and destinations (no secrets):**
- `sd:/luma/payloads/firmftp-debug-b355cb031ab2.firm`.
- Existing user firmware and `sd:/3ds/firmftp/firmftp.ini`, preserved.
- Keep `upload_mode=direct`, `allow_writes=1`, `log_file=1`, `log_level=info`.
- The client uses one new `firmftp-resume-<id>` directory under the FTP root.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN, local X
unlock. Only disposable fixtures and normal rotating logs. No recursive cleanup,
card fill, power cuts or AP changes.

**Numbered launch and client-test steps:**
1. Safely eject the SD and cold-launch `firmftp-debug-b355cb031ab2` directly through
   Luma. Wait for FTP ready, press X, confirm unlock says direct uploads.
2. From `/Users/animus/Developer/3ds-ftp-firm`, run:
   `python3 tools/upload_resume_client.py --report local/upload-resume-001/prepare.json`
   It intentionally interrupts one disposable upload, reconnects and verifies its
   retained prefix. A transfer-failure message from that interruption is expected.
3. Only if phase one reports PASS, use START for full shutdown. Cold-launch the
   SAME payload without HOME Menu, wait for FTP ready and unlock again with X.
4. Run:
   `python3 tools/upload_resume_client.py --resume-from local/upload-resume-001/prepare.json --report local/upload-resume-001/resume.json`
   It checks that the prefix is unchanged, resumes at SIZE using REST/STOR,
   verifies the complete 262,161-byte payload, then removes its own test files.
5. Use START, confirm normal boot, power off and remount the card. Return both
   reports and logs. The client prompts privately for credentials each time.

**Expected on-screen stage sequence and pass condition:** Config/radio/security,
DHCP, FTP ready, accepted direct-mode write unlock on both launches. Both client
phases PASS, with the same retained-prefix size/hash across reboot and a matching
complete-file hash after resume. Phase-one PASS alone does not prove persistence.

**Timeout/failure checkpoints and what to photograph or save:** Startup remains
cancellable with START. Client socket deadline is 60 seconds; prefix-read retry
window is 15 seconds. If either phase fails, stop, retain its report/directory,
use START and remount the card. Do not remove power during a write or repeat a
phase over its existing report. A screen photo is optional for an early exception.

**Safe exit, recovery, and rollback steps:** START drains/closes/syncs and powers
off. Never remove the card during writes. Known-good bundle
`dist/firmftp-debug-0ddc9f60694a` remains available, SHA-256
`9e92e200b12b978366743b672e3a783548f64b220436c01c4791cc13515192d0`.
Remove `upload_mode` from the INI before using that older parser. Preserve boot.firm.

**Requested result fields:** Displayed build ID, two cold-launch confirmations,
`prepare.json`, `resume.json`, private log paths, shutdown and normal-boot results.
Existing hardware/AP details are reused. No AP outage is required.
