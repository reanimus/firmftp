# M6-LOG-007 / User-facing INFO and FTP events — HARDWARE_PENDING

**Test ID / milestone:** M6-LOG-007 / logging policy. One normal cold launch.
The M6-PERSIST-001 client checks passed; startup absence/extended outage, the full
M6 gate and recent shutdown/normal-boot observations remain unproven. No AP outage
is requested for this test. M6-004 remains the known-good recovery rollback.

**Question or hypothesis:** Does INFO give clear scanning/connection/service and
file-transfer events without low-level EAPOL/DHCP/hardware progress or routine
rekey chatter, while transfers, controls and normal shutdown remain correct?

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `cbc5b60cd5f1b11126bd11f53b89808dc0fac59a9b19e405820fe3181c950c87`.
Build-input SHA-256 `6f526165ad7b124fe91f92263bb0ba9b3d81427f08bbc78e58930e03ac888202`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 380928 /
`c3cd3cbd7fe7c46e49e9cbc2ccf9c69da6714e9faf065695a6116e367e835533`.

**Build mode / embedded build ID:** debug / `firmftp-debug-6f526165ad7b`.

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



**Changed since last known-good build:** Relative to the last deployed persistent
build, move internal progress and clean-attempt summaries to DEBUG, classify
failures explicitly, and emit high-level network/FTP events at appropriate levels.
Each FTP session gets a boot-unique ID. A fixed 64-event queue copies metadata in
network callbacks and drains in the application loop; overflow is counted/reported.
Uploads announce receipt after temporary-file creation and completion after
sync/close/publication; downloads announce completion only after ACKs and close.
No credentials or raw commands are logged. File events now contain validated
FTP-relative paths, so sanitize filenames before sharing logs publicly.
The ARM11-owned PIO radio-state object moves into the existing fixed FCRAM arena
to preserve the CPU RAM reserve; no DMA/register/controller changes.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4; full power-off,
launch directly through Luma without HOME Menu.

**AP/security/channel settings needed:** Existing two Omada EAP660 access points,
2.4 GHz WPA2-PSK/CCMP. Keep the network available. No restart, extended outage,
security/configuration change or deliberate rekey wait is required.

**Exact SD files and destinations (no secrets):**
- `firmftp.firm` → `sd:/luma/payloads/firmftp-debug-6f526165ad7b.firm`.
- Existing private `sd:/3ds/firmftp/firmftp.ini` and validated user firmware.
- Keep `log_level=info`, `log_file=1`, current scrollback and existing write opt-in.
- Automatic `sd:/3ds/firmftp/events-6f526165ad7b-<000..999>.log`.
- Fresh `sd:/ftp/ftp-fixtures-<random>/sentinel.bin`, paired with host
  `local/log-levels-007/manifest.json`; client writes disposable files only there.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN, existing
export root/private credentials. File logging creates a new file outside the FTP
root. Allow about 33 MiB for new disposable fixtures. Existing files are preserved.
Configured write opt-in and X unlock remain required. No full-card fill, live-card
removal or intentional power cut.

**Numbered launch and client-test steps:**
1. If deployment and fixture preparation have not already been completed:
   `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-6f526165ad7b --sd-root /Volumes/Depth --reuse-config`
   `python3 tools/ftp_client.py prepare --sd-root /Volumes/Depth --host-dir local/log-levels-007`
   Prepare only once; host directory must be new. Eject normally.
2. Cold-launch and verify `firmftp-debug-6f526165ad7b`. Top-screen INFO should show starting
   Wi-Fi, scanning, connecting and connected/service-ready. Bottom-screen progress
   remains detailed; it is a status display, not the filtered log.
3. Run:
   `python3 tools/ftp_client.py run --manifest local/log-levels-007/manifest.json --report local/log-levels-007/result.json`
   Enter private address/credentials at prompts. Let the client check locked writes
   before pressing X when requested. Expect client connection/login messages and
   receiving/sending/completion lines with session IDs and virtual file paths.
4. Let the client finish its integrity/cancellation/reconnection checks. Its one
   intentional malformed command must produce a rejection warning, not a failed
   test. Cancelled/failed transfers must not be labeled complete. No need to wait
   for a GTK update; if one occurs naturally it should not add INFO rekey/readiness
   messages. The exact quiet-rekey/filter behavior is also covered by host tests.
5. Optionally press L+R once: full DEBUG diagnostics should still be visible on
   explicit request. START should report stopping/stopped and shutdown at INFO,
   with no WARN merely for cancelling the service. Confirm normal boot afterward.

**Expected on-screen stage sequence and pass condition:** The bottom screen keeps
radio/scan → WPA2 → DHCP → FTP SERVING progress. At INFO the top log omits SDIO,
BMI/HTC/WMI, EAPOL, DHCP and key-update stage traces, configuration internals and
clean-attempt summaries. Client/file events remain visible. The client returns
PASS with matching hashes. START closes the optional log and shuts down cleanly.
An explicit L+R request still overrides the level filter for that snapshot.

**Timeout/failure checkpoints and what to photograph or save:** Existing individual
operation deadlines remain; overall service/retry lifetime stays unlimited.
No AP outage is needed. Record the displayed build/stage/error and automatic log
for unexpected failure. The queue-full warning indicates omitted FTP events,
not silently lost transfer data; report it if observed in this normal test.
No A-save step. Do not remove mounted media or cut power during a write.

**Safe exit, recovery, and rollback steps:** START drains/syncs/closes the log,
unmounts SD and powers off. B stops service; L+R appends diagnostics.
Previous persistent payload: `dist/firmftp-debug-3ced3c443e97` (same INI format).
`python3 tools/prepare_sd.py --bundle dist/firmftp-debug-3ced3c443e97 --sd-root /Volumes/Depth --reuse-config --keep-old`
M6-004 recovery rollback additionally requires its pre-logging INI from
`local/logging-deploy/original.ini`; do not share its private contents.

**Requested result fields:** M6-LOG-007; displayed build ID; cold/direct-Luma launch;
INFO readability and absence of protocol chatter; useful client/file events;
client PASS and expected malformed-command rejection; any queue-full warning;
START shutdown and unchanged normal boot. AP identity is already recorded.
