# M6-PERSIST-001 / Persistent startup and reconnection — HARDWARE_PENDING

**Test ID / milestone:** M6-PERSIST-001 / M6 reliability. One cold launch.
M6-004 remains the hardware-tested rollback. The ten-launch and 30-minute mixed
transfer gates remain pending; simulated long runtimes are host evidence only.

**Question or hypothesis:** Does the persistent-service build connect normally and
preserve transfer integrity? If a brief AP restart is convenient, does it recover
with fresh sessions and write relocking? Startup absence and extended outage
hardware checks are deferred; no prolonged network disruption is requested.

**Procedure revision:** Operator constraints supersede the original bundled test
procedure. The deployed artifact is unchanged; no rebuild or redeployment needed.

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `da59a9a5596934709b509aa0dfdb1e9a9117918f36cc2fcd46f70d449518c475`.
Build-input SHA-256 `3ced3c443e976d15e9e96a117888340bcabf01965cf70baa21d3cc372aa70667`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 376832 /
`a4fcc6b252832d19719e03b6d8a3e269690e96da7f434cd9abf0e99c1321edc1`.

**Build mode / embedded build ID:** debug / `firmftp-debug-3ced3c443e97`.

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



**Changed since last known-good build:** Remove total FTP-service lifetime, outage
and retry-count caps; retry recoverable startup and later connection failures.
Rescan waits are 1, 2, then at most 5 seconds, reset after reaching service.
Transport timeouts may repeat a clean radio bootstrap. Individual operations
retain deadlines and local cancellation. Progressing transfers have no absolute
lifetime cap; inactive transfers still expire. Network time survives hardware tick
wraps. Diagnostic history keeps the latest 16 attempts and separate boot totals.
The chronological logger, severity filtering, scrollback, START shutdown and L+R
snapshot from the recent logging candidates remain in this build.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4; full power-off,
launch directly through Luma without HOME Menu.

**AP/security/channel settings needed:** Existing two Omada EAP660 access points,
2.4 GHz WPA2-PSK/CCMP on the configured network. Leave it available for the
normal test. An optional brief restart must actually interrupt the console's link;
with two APs, restarting one may leave it connected through the other. A run with
no observed link loss does not establish recovery. Preserve security settings.

**Exact SD files and destinations (no secrets):**
- `firmftp.firm` → `sd:/luma/payloads/firmftp-debug-3ced3c443e97.firm`.
- Existing private `sd:/3ds/firmftp/firmftp.ini` and validated user firmware.
- Keep current logging settings and configured write opt-in; no INI edits required.
- Automatic `sd:/3ds/firmftp/events-3ced3c443e97-<000..999>.log`.
- Fresh `sd:/ftp/ftp-fixtures-<random>/sentinel.bin`, paired with host
  `local/persistent-001/manifest.json`; client creates disposable files only there.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN, existing
export root and private credentials. File logging creates a new file outside the
FTP root. The client writes roughly 33 MiB of disposable fixtures plus a small
post-recovery round trip; allow free space. Existing files are preserved.
Writes require configured opt-in and X unlock, separately before and after loss.
No full-card fill, live-card removal or intentional power cut.

**Numbered launch and client-test steps:**
1. If deployment and fixture preparation have not already been completed:
   `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-3ced3c443e97 --sd-root /Volumes/Depth --reuse-config`
   `python3 tools/ftp_client.py prepare --sd-root /Volumes/Depth --host-dir local/persistent-001`
   Prepare only once; the host directory must be new. Eject normally.
2. Leave the network available. Cold-launch and verify `firmftp-debug-3ced3c443e97`.
   Wait for FTP SERVING with a valid address and writes locked.
3. On the host, run:
   `python3 tools/ftp_client.py run --manifest local/persistent-001/manifest.json --report local/persistent-001/result.json`
   Enter address and credentials only at its private prompts. Let the client
   check locked writes before pressing X when requested. It checks hashes,
   cancellation, simultaneous clients and repeated connections.
4. Optional recovery coverage: add `--recover` to the command in step 3 only if a
   brief network interruption is convenient. At its prompt, restart the AP/network
   normally or interrupt it briefly and restore it immediately. Do not hold it
   offline to reach a time threshold or wait for a screen checkpoint. Record
   whether the console actually detected link loss.
5. With `--recover`, wait for FTP SERVING again before confirming in the client.
   It verifies old-session closure, write relocking and a fresh upload/download
   after another X unlock. If no recovery test is run, mark it deferred.
6. Optionally press L+R for detailed resource counters. START shuts down gracefully
   and closes the automatic log. Confirm normal boot, then remount the SD.

**Expected on-screen stage sequence and pass condition:** Initial radio/scan →
association/WPA2 → DHCP → FTP SERVING; client success and matching hashes.
For optional observed link loss: SEEKING NETWORK / RADIO RESCAN → FTP SERVING,
old sessions closed, writes relocked, and post-recovery hashes matching.
Transport stalls may show RADIO RESTART WAIT before a clean bootstrap.
No minimum outage duration is required. Host tests cover repeated retry policy
and simulated long runtimes; extended absence and startup-absence hardware
coverage remain pending. A short recovery pass does not imply those checks passed.

**Timeout/failure checkpoints and what to photograph or save:** Individual hardware,
scan, association, authentication and DHCP deadlines remain. Recoverable failures
retry indefinitely; there is no overall connection or service timeout. Invalid
firmware/protocol and unsafe storage/controller cleanup remain terminal errors.
If the AP has been restored for two minutes without service, record stage/error
and approximate time, request L+R, then START; this is an observation checkpoint,
not a firmware timeout. Save the automatic log and client result. No A save step.
Never force power off or remove mounted media during a write.

**Safe exit, recovery, and rollback steps:** START drains/syncs/closes the log,
unmounts SD and powers off. B stops service; L+R appends requested diagnostics.
Known-good rollback is `dist/firmftp-debug-579fed609320`. Restore the pre-logging
private INI from `local/logging-deploy/original.ini` before selecting that older
payload, which rejects new logging keys. Preserve all credentials privately.
`python3 tools/prepare_sd.py --bundle dist/firmftp-debug-579fed609320 --sd-root /Volumes/Depth --reuse-config --keep-old`

**Requested result fields:** M6-PERSIST-001; displayed build ID; cold/direct-Luma
launch; client result/hash checks; optional observed link loss, recovery time and
write relocking, or recovery deferred; automatic log; START shutdown and unchanged
normal boot. Startup absence/extended outage are deferred. Console/AP identity is
already recorded. Do not include SSID, password or private addresses in reports.
