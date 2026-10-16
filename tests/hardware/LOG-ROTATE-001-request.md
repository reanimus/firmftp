# LOG-ROTATE-001 / Bounded file logs — HARDWARE_PENDING

**Test ID / milestone:** LOG-ROTATE-001; reliability follow-up, one cold launch.

**Question or hypothesis:** Do size/count rotation and header checks work on SD
while FTP remains responsive, and do old logs/config/boot files remain intact?

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `3387e59a9313fc3624fc00e35a76ca13353960db81ed1af00e74c49680bc236f`.
Build-input SHA-256 `6c786392bf20115a0b8861649940be39b34c809528d9f7ab7eec6c29ab4be727`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 385024 /
`4620df71bf85ab267f51026d48cf68bdb9fde11a7fd86ca90fcde965981c5479`.

**Build mode / embedded build ID:** debug / `firmftp-debug-6c786392bf20`.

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



**Changed since last known-good build:** Stable events.log / events.N.log rotation
across builds/boots; configurable file size/count, default 1 MiB/eight files. Known
headers are checked before removing/renaming, and unknown files are preserved.
Sync/close precede rotation; ERROR's write-and-sync tracking spans rotations.
Legacy build-named logs stay untouched. Logging buffers now use the existing
FCRAM arena; no memory limit is weakened. Documentation separates current guides
from preserved development history. No radio/FTP protocol change.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Fully power off,
then launch directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
Keep AP available and the host network interface stable. No outage requested.

**Exact SD files and destinations (no secrets):**
- Payload: `sd:/luma/payloads/firmftp-debug-6c786392bf20.firm`.
- Existing private `sd:/3ds/firmftp/firmftp.ini` and validated firmware.
- Temporary test settings: `log_file_max_bytes=4096`, `log_keep_files=3`.
  Keep INFO, file enabled, existing credentials/root/write configuration unchanged.
  Original INI is saved at `local/log-rotation-deploy/original.ini`.
- New reserved output: `sd:/3ds/firmftp/events.log`, `events.1.log`, `events.2.log`.
  Legacy `events-<build>-<NNN>.log` files are preserved.
- Existing verified fixture manifest: `local/export-root-001/manifest.json`.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN. Rotation
may delete only validated reserved events.log/events.N.log files. Test configuration
changes only the two rotation limits. Readback client makes no FTP writes. No
NAND, bootloader or existing user-file modifications. No power-loss experiment.

**Numbered launch and client-test steps:**
1. Eject normally and cold-launch. Confirm `firmftp-debug-6c786392bf20`, FTP SERVING, and file
   logging on. Full-SD export's WARN remains expected.
2. Run `python3 tools/ftp_client.py run --readback-only --manifest local/export-root-001/manifest.json --report local/log-rotation-001/result.json`.
   Enter address/credentials at prompts. Keep writes locked.
3. During the large readback, press L+R once for a diagnostic snapshot. Release,
   wait at least six seconds, then press L+R again. This supplies enough log data
   for several small-file rotations. Confirm the top-screen log remains usable.
4. Expect client PASS and no file-log failure. Press START to shut down safely,
   confirm normal boot, then remount the SD. Leave logs/config for inspection.

**Expected on-screen stage sequence and pass condition:** Radio → scanning →
connecting → FTP SERVING. Snapshot text appears normally; file status stays on.
All existing readbacks match hashes. SD inspection finds at most three new log
files, each <=4096 bytes with the recognized header/build identity, ordered newest
in events.log, with shutdown in the newest retained file. Legacy logs are intact.

**Timeout/failure checkpoints and what to photograph or save:** Individual jobs
retain deadlines; service has no overall cap. If File log shows FAILED, preserve
all reserved files and the screen error, then START. Do not delete a collision to
hide a failure. Header/close/rename errors stop the file sink while screen logging
continues. L+R is best effort; its optional tail may be marked truncated.

**Safe exit, recovery, and rollback steps:** START drains, syncs, closes, unmounts
and powers off; B stops service. Restore the backed-up INI before rolling back to
`dist/firmftp-debug-0e3d10a0c698` (older payload rejects the new keys):
`python3 tools/prepare_sd.py --bundle dist/firmftp-debug-0e3d10a0c698 --sd-root /Volumes/Depth --reuse-config --keep-old`.
After collecting this run, restore the desired normal limits (1 MiB/eight files
unless configured otherwise). Never remove mounted media or cut power during writes.

**Requested result fields:** LOG-ROTATE-001; displayed build; direct cold launch;
readback PASS/failure; two accepted snapshots, responsive scroll and file status;
START shutdown and unchanged normal boot. Remounted SD supplies rotation evidence.
Across-boot retention and injected failures are host-tested; the complete M6 gate
remains pending. No additional launch is requested for this focused check.
