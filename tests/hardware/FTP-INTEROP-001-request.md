# FTP-INTEROP-001 — HARDWARE_PENDING

**Test ID / milestone:** FTP-INTEROP-001; control-channel interoperability.

**Question or hypothesis:** Do Telnet-framed ABOR and orderly QUIT work on the
native server without losing the control session or truncating a completed upload?
Also check binary/type aliases, LF command endings and literal LIST arguments.

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `cbc43eea222e85385861b09a33bf0672184ad8613ce193a2122e64430c26c7e5`.
Build-input SHA-256 `02a4ca9adf061011a109e489b9d9fd4a389a1ba03cfc7c1e8a46b82fbfb9b585`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 402432 /
`10af1e454e406d1ed48f2f266d3c4a0dd4b395735d23cedf9fc764f59d5cdbd8`.

**Build mode / embedded build ID:** debug / `firmftp-debug-02a4ca9adf06`.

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



**Changed since last known-good build:** Since b355cb031ab2: bounded incremental
Telnet framing/option refusal, LF-only commands, TYPE L 8 and case-insensitive
TYPE/MODE/STRU keywords, XCWD/XPWD/XCUP, ALLO 202, orderly QUIT and 425 for a data
connection that never opens. LIST arguments remain literal paths. No radio,
filesystem mutation, configuration or session-capacity changes. TYPE A file
conversion and full command pipelining remain unsupported.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4; full power
off, launch directly through Luma without HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
Keep AP and host network interface stable. No outage or prolonged soak.

**Exact SD files and destinations (no secrets):**
- `sd:/luma/payloads/firmftp-debug-02a4ca9adf06.firm` from the matching bundle.
- Existing firmware and `sd:/3ds/firmftp/firmftp.ini`, preserved.
- Keep existing direct uploads, allow_writes=1, log_file=1 and log_level=info.
- Client creates one unique `firmftp-interop-<id>` folder inside the FTP root.

**Preconditions and permitted writes:** Backed-up/spare SD and trusted LAN;
press X to unlock writes. Only disposable files in that new folder and the usual
rotating logs. No recursive deletion, card-fill or intentional power interruption.

**Numbered launch and client-test steps:**
1. Deploy the compiled bundle while the card is mounted:
   `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-02a4ca9adf06 --sd-root /Volumes/Depth --reuse-config`
   Safely eject, cold-launch the displayed build and wait for FTP ready.
2. Press X. From `/Users/animus/Developer/3ds-ftp-firm`, run:
   `python3 tools/ftp_interop_client.py --report local/ftp-interop-001/result.json`
   Enter address/credentials only at its private prompts. Use a fresh report path.
3. Expect six PASS checks: syntax/aliases, literal LIST, fixture upload,
   Telnet abort and same-session readback, QUIT upload completion/readback, cleanup.
   The approximately 2 MiB fixture is uploaded once; a 65,537-byte upload exercises
   QUIT before data EOF. Both completed readbacks must match SHA-256.
4. Press START, confirm safe shutdown and normal boot, then remount SD.
   Return the report and console log. Photos are optional on a normal pass.

**Expected on-screen stage sequence and pass condition:** Config/radio/security,
DHCP, FTP ready, local write unlock. The intentional abort is expected; it should
not generate a malformed-command warning or require reconnecting that session.
The QUIT upload must finish before disconnect, and all report checks must pass.
A scripted pass does not establish Transmit's exact abort sequence; repeat the
ordinary-client cancellation check afterward with its known two-transfer/Binary setup.

**Timeout/failure checkpoints and what to photograph or save:** Socket operations
have 60-second deadlines. Stop on FAIL and retain the generated folder/report.
If startup fails, record build/stage/result. START remains available while seeking
Wi-Fi. Do not remove the card while powered on or during writes.

**Safe exit, recovery, and rollback steps:** START drains storage and shuts down.
Known-good bundle `dist/firmftp-debug-b355cb031ab2` remains available; payload
SHA-256 `f46738be5d0080dee36ea2e933ead266dd0053d53b5d7f6f85c277c42f9f0f39`.
It uses the same INI schema. Preserve boot.firm and unrelated payloads/files.

**Requested result fields:** Displayed build ID, cold-launch confirmation,
result.json, console log, shutdown and normal-boot observations. Existing console,
loader and AP record reused. Native behavior remains HARDWARE_PENDING until run.
