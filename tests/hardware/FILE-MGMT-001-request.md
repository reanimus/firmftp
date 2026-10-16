# FILE-MGMT-001 / File management — HARDWARE_PENDING

**Test ID / milestone:** FILE-MGMT-001; reliability follow-up, one cold launch.

**Question or hypothesis:** Do create/delete/rename/move, staged replacement and
open-object locks work on the native SD while preserving interrupted destinations?

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `8fee067b761f316d2fb80b63d5d2ac33b6e4cfceb25386973be53faa36d371bd`.
Build-input SHA-256 `651a86b1ff87702f93056b18771d57056bf1ef73032199597508ba62b2d8f680`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 392704 /
`7ffd9117ed6d3de20c32721709aa18b23801bca9ff3683f7f8facfeacff12b33`.

**Build mode / embedded build ID:** debug / `firmftp-debug-651a86b1ff87`.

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



**Changed since last known-good build:** MKD/RMD/DELE/RNFR/RNTO (XMKD/XRMD aliases),
local-unlock-gated replacement uploads, shared-reader/exclusive-writer FatFs locks,
resolved ancestor/self-descendant checks, typed removal and serialized replacement
with backup/rollback. New INFO metadata completion logs. The 44,000-byte firmware
input buffer moves to the existing reserved FCRAM workspace to preserve ARM11
memory limits. No new memory mapping, FIRM segment, radio or security protocol.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Fully power off,
then launch directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
Keep AP available and host network interface stable. No outage requested.

**Exact SD files and destinations (no secrets):**
- Payload: `sd:/luma/payloads/firmftp-debug-651a86b1ff87.firm`.
- Existing `sd:/3ds/firmftp/firmftp.ini`, validated firmware and configured root.
- Existing `allow_writes=1`; no new configuration keys or temporary logging limits.
- Client creates only one unique `firmftp-management-<id>` under the FTP root.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN. Writes
start locked. Client creates/replaces/deletes only its named disposable files and
empty directories in that unique directory; at most a few MiB. No recursive delete,
AP interruption, card-fill or power-loss experiment. Existing logs rotate normally.

**Numbered launch and client-test steps:**
1. Cold-launch, confirm `firmftp-debug-651a86b1ff87` and FTP SERVING; leave writes locked.
2. Run `python3 tools/file_management_client.py --report local/file-management-001/result.json`.
   Address/credentials are prompted privately. If FTP port differs, add `--port`.
3. When prompted, press X once on the console, then Return in the client.
   Expect create, replacement/empty/interrupted replacement, file/directory move,
   refusal of wrong types/nonempty directories/existing rename targets, and locks
   during an open download. Client then removes only its own named fixtures.
4. Expect PASS. If available, use an ordinary FTP client's create/rename/delete UI
   on a separate disposable directory; this is additional compatibility evidence.
5. START for safe shutdown, confirm normal boot, then remount SD for log inspection.

**Expected on-screen stage sequence and pass condition:** Radio → scanning →
connecting → FTP SERVING. File-management completion events appear at INFO.
Expected busy (450) and denied (550) test replies are not storage ERROR events.
Client hashes pass; interrupted replacement preserves old contents, no lock bypass,
normal shutdown and unchanged normal boot.

**Timeout/failure checkpoints and what to photograph or save:** Client operations
have a 30-second socket deadline. If FAIL, keep its report and disposable directory;
use START and remount. Preserve screen/build/stage if early boot fails. Do not
manually remove any Fxxxxxxx.TMP/Bxxxxxxx.TMP files before inspection. FAT replacement
is not power-loss atomic; ambiguous errors preserve names for local recovery.

**Safe exit, recovery, and rollback steps:** START drains owned jobs, syncs/closes,
unmounts and powers off. B stops service. Known-good rotation build:
`python3 tools/prepare_sd.py --bundle dist/firmftp-debug-6c786392bf20 --sd-root /Volumes/Depth --reuse-config --keep-old`.
INI remains compatible. Never pull mounted media or cut power during writes.

**Requested result fields:** FILE-MGMT-001; displayed build; direct cold launch;
client PASS/failure; ordinary client/version if used; responsive UI; START shutdown
and unchanged normal boot. Remounted SD supplies chronological logs. Host-injected
failures and alias cases are not separate hardware passes. Full M6 gate remains pending.
