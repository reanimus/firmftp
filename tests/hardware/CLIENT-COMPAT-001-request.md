# CLIENT-COMPAT-001 — HARDWARE_PENDING

**Test ID / milestone:** CLIENT-COMPAT-001; client compatibility, one cold launch.

**Question or hypothesis:** Do resumed transfers, UTF-8 names, MLSD/MLST and actual
FAT timestamps work through native SD/PXI while preserving staged-upload safety?
Clock accuracy itself awaits the operator's independent UTC RTC synchronization.

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `65f6f2b84a768a5647158f0985e77991edf8c8dd77d5a4909d1ddd1f2b741ed6`.
Build-input SHA-256 `0ddc9f60694a982aaf2b1ceacaf85cd42fd1c5e5869f3f8e3acfc42599958fc6`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 396800 /
`9e92e200b12b978366743b672e3a783548f64b220436c01c4791cc13515192d0`.

**Build mode / embedded build ID:** debug / `firmftp-debug-0ddc9f60694a`.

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



**Changed since last known-good build:** REST RETR/STOR, bounded staged prefix copy,
MLSD/MLST/MDTM/OPTS, strict UTF-8 paths (255-byte virtual-path limit), real FAT dates,
one `timezone_offset_minutes` setting. Raw MCU RTC is read as UTC every second;
no RTC writes or NTP client. ARM9 sharing capacity is 65 files/32 directories,
100 FatFs lock slots. Radio/security code and FIRM segment locations are unchanged.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Full power off,
then launch directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
Keep AP available and host interface stable. No outage requested.

**Exact SD files and destinations (no secrets):**
- Payload `sd:/luma/payloads/firmftp-debug-0ddc9f60694a.firm`.
- Existing `sd:/3ds/firmftp/firmftp.ini`, firmware and configured root.
- `timezone_offset_minutes`: minutes east of UTC, -840..840, default 0.
  Set it to the local offset used for this card's FAT times (example UTC−7: -420).
  There is no automatic DST adjustment. RTC must independently contain UTC for
  accurate new times; the Nintendo OS clock offset is not read.
- Client creates only one unique `firmftp-compat-<id>` directory under FTP root.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN,
`allow_writes=1`. Local X unlock still required. Only disposable client files,
normal rotating logs and the distinct payload are written. No recursive delete,
card-fill, power-cut or AP outage test.

**Numbered launch and client-test steps:**
1. Cold-launch, confirm `firmftp-debug-0ddc9f60694a` and FTP SERVING.
2. Run `python3 tools/compatibility_client.py --report local/client-compat-001/result.json`.
   Address/credentials are prompted privately; use `--port` if needed.
3. Press X when prompted. Expect UTF-8 upload/listing, MDTM/MLST consistency,
   resumed-download boundary hashes, staged resumed upload, rejected out-of-range
   upload preserving contents, fact selection and explicit cleanup.
4. If available, browse the disposable files and try resuming a download in an
   ordinary FTP client. Record its name/version and observation separately.
5. START for safe shutdown, verify normal boot and remount SD for log inspection.

**Expected on-screen stage sequence and pass condition:** Scanning → connecting →
FTP SERVING. Client PASS and matching hashes; valid, consistent timestamp fields;
normal shutdown/boot. Clock accuracy is separate until RTC UTC sync is available.
The top screen's bitmap font may not render UTF-8 names; FTP and file logs retain
UTF-8 bytes. Logs stay at configured level.

**Timeout/failure checkpoints and what to photograph or save:** Client socket
inactivity deadline is 60 seconds. If FAIL, retain report and disposable directory,
use START and remount. Photograph early failures with build/stage. Do not delete
retained Fxxxxxxx.TMP/Bxxxxxxx.TMP files before inspection. Resuming a large upload
copies its prefix before accepting new bytes; clients may need longer deadlines.

**Safe exit, recovery, and rollback steps:** START drains jobs, closes/synchronizes,
unmounts and powers off. B stops service. Known-good file-management rollback:
`python3 tools/prepare_sd.py --bundle dist/firmftp-debug-651a86b1ff87 --sd-root /Volumes/Depth --reuse-config --keep-old`.
If a timezone key was added, restore the saved previous INI before rolling back;
older parsers reject unknown keys. Never remove mounted media or cut power.

**Requested result fields:** CLIENT-COMPAT-001; displayed build; cold launch;
client report; ordinary client/version if used; START shutdown and normal boot.
Remount SD for chronological logs. Native timing/cache behavior remains pending
until this run. Full M6 release acceptance remains a separate pending gate.
