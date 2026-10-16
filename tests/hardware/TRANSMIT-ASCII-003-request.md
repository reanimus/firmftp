# TRANSMIT-ASCII-003 — completed, focused HARDWARE_PASS

**Test ID / milestone:** TRANSMIT-ASCII-003; ordinary-client ASCII and five parallel transfers.

**Question or hypothesis:** Does Transmit's existing five-transfer configuration
work with the operator's increased server session limit, including automatic text
versus binary selection and byte-correct round trips?

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `f8b8e228b7917919793a89ae0b2f6a8362e249a88186ac4e8e40453d75e2c70b`.
Build-input SHA-256 `2373ac09d50ef08d81e1dc9889402ee6905bbac112f28dc84ce6e1eb0b8c2e15`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 406528 /
`d3d2ea53141be9143545cd38cce391187ea3eca73364984e27d6766f8021c490`.

**Build mode / embedded build ID:** debug / `firmftp-debug-2373ac09d50e`.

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



**Changed since last known-good build:** No binary changes. Operator set
max_sessions=5 and reconnected Transmit after FTP-ASCII-001 passed. This is the
procedure/evidence record for the completed follow-up, not a request to repeat it.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Operator
already connected Transmit; no additional cold launch requested.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz;
keep the host network stable.

**Exact SD files and destinations:** Existing payload/configuration/firmware.
Only `/firmftp-transmit-2cb507a4dce7/` for new fixtures; local sources/readback
under `local/transmit-ascii-003/`. Five distinct 2 MiB .bin files, LF UTF-8 text,
CRLF text, and text without a final newline. No unrelated file transfers.

**Preconditions and permitted writes:** Trusted LAN, existing local write unlock.
No settings changed by the agent; Transmit remained at five simultaneous transfers.

**Numbered launch and client-test steps (completed):**
1. Inspect Transmit's five-transfer preference and text extensions.
2. Upload the unique folder through Transmit; observe five simultaneous progress
   rows and inspect the transcript for TYPE A/I and transfer completion.
3. Download the folder into the fresh local readback directory, again observing
   five simultaneous transfers; compare binary hashes and expected LF text bytes.
4. Disconnect in Transmit, use START, confirm normal boot and remount SD.
5. Read the exact-build log/configuration and compare all eight files directly
   from SD. Preserve the disposable folder as evidence.

**Expected on-screen stage sequence and pass condition:** Eight successful file
uploads/downloads (UI counts nine items including the folder), no session-limit
refusal, five overlapping transfers and matching contents. ASCII SIZE 550 and
LIST option probing are expected compatibility fallbacks, not failures.

**Timeout/failure checkpoints and what to photograph or save:** Preserve UI
errors/transcript and partial fixtures on failure; do not retry blindly or
interrupt console power during writes. Both transfer batches completed normally.

**Safe exit, recovery, and rollback steps:** Wait for idle, disconnect, START
for safe shutdown. Existing rollback bundle b043b4ce6a64 remains available.
No boot.firm, NAND, bootloader or unrelated-file changes.

**Requested result fields / evidence collected:** Transmit 5.11.7/macOS 27.0.1,
five-session configured limit, five parallel transfers in each direction, all
hashes and text comparisons, sanitized console log and selected UI transcript
excerpts. Operator answered Done to the shutdown/normal-boot/remount request;
exact cold-launch steps were not separately described. See
[results](TRANSMIT-ASCII-003-result.json).

All requested checks passed. No repeat is requested; the disposable directory
remains on SD. No packet capture was taken.
