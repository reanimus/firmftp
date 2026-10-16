# TRANSMIT-ABORT-002 — HARDWARE_PENDING

**Test ID / milestone:** TRANSMIT-ABORT-002; ordinary-client cancellation/resume.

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



**Changed since last known-good build:** None; scripted FTP-INTEROP-001 passed on this exact artifact. This is the actual Transmit cancellation follow-up.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Operator has reconnected Transmit. No repeat cold launch requested.

**AP/security/channel settings needed:** Existing Omada EAP660, WPA2-CCMP 2.4 GHz; stable host network.

**Exact SD files and destinations:** Existing payload/configuration/firmware unchanged. Reuse only disposable `/firmftp-transmit-1069f17ddd3b/`; read existing `resume.bin`, create `abort-upload.bin`. Local files stay under `local/transmit-abort-002/`.

**Preconditions and permitted writes:** Trusted LAN; press X for upload test if needed. Only named disposable fixture may be uploaded/resumed; existing 32 MiB source stays untouched.

**Numbered launch and client-test steps:**
1. Operator reconnects Transmit; agent navigates to existing disposable fixture directory.
2. Download resume.bin to a fresh local directory; cancel while active, inspect transcript for ABOR and replies, resume if offered and verify hash.
3. Upload abort-upload.bin, cancel while active, inspect transcript, resume and download completed file for SHA-256 comparison.
4. Disconnect when idle; operator uses START, confirms normal boot and remounts SD for logs.

**Expected on-screen stage sequence and pass condition:** Transfer cancellation terminates promptly without malformed-command response; subsequent operations work. Resumed files match original 33,554,432-byte fixture. Record whether client reuses or reconnects its transfer control session.

**Timeout/failure checkpoints and what to photograph or save:** Record UI errors and transcript; no repeated blind retries. Preserve partial disposable files if failure occurs.

**Safe exit, recovery, and rollback steps:** Cancel transfers then disconnect Transmit; START for safe shutdown. Same rollback bundle listed in FTP-INTEROP-001 request. No SD changes while console is on.

**Requested result fields:** UI cancellation/recovery behavior, FTP reply order, resume offsets, hashes, console log and safe-shutdown observation. Exact Transmit TCP wire framing is not established without a packet capture.
