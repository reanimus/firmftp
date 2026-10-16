# RELIABILITY-002 — HARDWARE_PENDING

**Test ID / milestone:** RELIABILITY-002; focused AP-loss recovery retry.

**Question or hypothesis:** Does a fresh client log in after AP recovery, does an
active probe confirm that the old control session was invalidated, and do write
relocking and subsequent binary/ASCII integrity checks pass? RELIABILITY-001
already passed 1813.146 seconds of mixed transfers (246 jobs). Its client timed
out passively waiting for the old socket, before testing the restored service;
the native log shows FTP readiness restored after 69.213 seconds. No repeat soak.

**Source revision / dirty-tree patch digest:** FIRM source UNBORN,
dirty=True; archived source.patch SHA-256 `328b76a975ce1bb85d2df5e5b8d80f78cb597737c8f6a125f86e1658fe8e2b37`;
FIRM build-input SHA-256 `b7166b1b6a07f057410d21fd042243b10133f1db8b574106086fc66f2e9d1788`. The new host-only runner and
its two extended helper clients are separate from that immutable FIRM bundle:
client-file-index SHA-256 `82be9d4847809c36fc627357550ca50a9373ba65dbe9da7d9754d9a9eea8d327` (SHA-256 of sorted JSON filename/hash index).
Their exact hashes accompany `dist/reliability-client-82be9d484780`.

**FIRM filename / byte size / SHA-256:** `firmftp-debug-b7166b1b6a07.firm` /
406528 / `229e829e9cd62babb576d4d4777e26239300dc361e0ee839c029ca690a3cd883`.

**Build mode / embedded build ID:** debug / `firmftp-debug-b7166b1b6a07`.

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





**Changed since last known-good build:** No native changes or SD deployment.
The host runner now verifies a fresh login first, then sends NOOP on the stale
control socket to elicit EOF/reset from the recovered stack. Lost teardown packets
can leave the host socket open even after correct server cleanup. A timeout still
fails; a successful old-session NOOP fails. Stages now identify fresh-login failure
separately. Probe wait is bounded to five seconds total and 4096 received bytes.
All 782 native input hashes and the mounted FIRM hash match the existing bundle.
`make test-host` passed 28 C sanitizer runs and 167 Python tests, including the real
C FTP core in both upload modes and a lost-teardown simulation. Host restart tests
are not native AP evidence. No new FIRM was compiled or needed.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Fully power
off, then launch directly through Luma without visiting HOME Menu. The separate
ten-explicit-cold-launch acceptance target remains pending.

**AP/security/channel settings needed:** Existing two Omada EAP660 APs,
WPA2-CCMP / 2.4 GHz on console. Keep the host network interface stable. Restart
the serving AP briefly and observe actual loss/seeking followed by FTP ready.
If the other AP prevents loss, do not claim recovery. No prolonged outage needed.

**Exact SD files and destinations (no secrets):** Existing
`sd:/luma/payloads/firmftp-debug-b7166b1b6a07.firm`, validated firmware under
`sd:/3ds/firmftp/firmware/ar6014-nwm-11264/`, and `sd:/3ds/firmftp/firmftp.ini`.
Keep `max_sessions=5`, `upload_mode=direct`, `allow_writes=1`, `log_file=1`,
`log_display_level=info`, `log_file_level=debug` and other settings unchanged.
The runner creates a new `/firmftp-reliability-<12 hex digits>/` within the FTP root.
Leave the previous test directory and logs intact; evidence has been collected.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN, enough
space for less than 16 MiB of concurrent fixtures and existing bounded rotating
logs. Close Transmit and other clients. Successful jobs remove only their exact
files and empty child directories. Failed jobs, parent, sentinel and direct
interrupted prefix remain. No recursive deletion, NAND/boot writes, card-fill or
intentional power loss. Python 3.9+ standard library; no new packages needed.

**Numbered launch and client-test steps:**
1. Safely eject the SD, cold-launch the existing build, wait for FTP ready and
   press X to unlock writes. Check the displayed build ID.
2. From `/Users/animus/Developer/3ds-ftp-firm`, run:

   ```sh
   python3 tools/reliability_client.py --seconds 0 --workers 3 --upload-mode direct --recover --build-id firmftp-debug-b7166b1b6a07 --report local/reliability-002/result.json
   ```

   Credentials and IP are prompted privately. Use a fresh report path for a retry.
   Help: `python3 tools/reliability_client.py --help`.
3. One brief concurrent binary/ASCII round runs. Zero seconds means one round,
   not a 30-minute soak. At the readiness prompt, return when ready to restart
   the AP promptly; no interrupted upload opens before that confirmation.
4. Restart the serving AP when instructed. Keep the console powered on, observe
   loss/seeking, then wait for FTP ready / writes locked. Confirm `yes` only if
   observed. Enter a changed IP privately if needed; blank retains the old IP.
5. The client tests fresh login, actively probes the stale control socket, checks
   write relock, sentinel and retained direct-upload prefix. When prompted,
   press X to unlock again. Binary/ASCII readback, cancellation and reconnect
   checks then run, followed by one final sentinel check.
6. On PASS or FAIL use START for safe shutdown. Confirm normal boot works, then
   remount at /Volumes/Depth. Keep generated files and rotating logs for review.

**Expected on-screen stage sequence and pass condition:** Startup, FTP ready,
local unlock, brief transfer activity; AP loss/seeking/scanning/connecting, FTP
ready / locked; re-unlock, transfers, shutdown. Report must show PASS for fresh
login, active old-control invalidation, recovery lock/data, post-recovery integrity
and final sentinel. `thirty_minute_soak=false` is expected for this short retry.
Console log must corroborate actual link loss and clean recovery. Expected probe
refusals and interrupted-upload cancellation are not unexpected storage errors.

**Timeout/failure checkpoints and what to photograph or save:** Report separates
fresh login from stale-socket probing. Runner network inactivity limits are 30s,
helpers 60s, stale probe five seconds total. A probe timeout is inconclusive about
server-side session invalidation, not proof that Wi-Fi failed. If DHCP assigns a
new address, the old address may be unreachable and cause this check to fail even
though fresh login passed. Retain that result for log correlation; do not treat
it as a pass. No repeated AP outages needed if the script fails. Ctrl-C/interruption
fails the result. Record displayed stage/error on console failure. START works
while seeking; never remove the card while powered on or writing.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts and powers
off. No SD update needed. Current native artifact and symbols remain in
`dist/firmftp-debug-b7166b1b6a07`; previous `2373ac09d50e` is retained on the host.
Remove the two specific log-level keys before using that older strict parser.
Preserve boot.firm and unrelated files; do not delete temporary-looking files blindly.

**Requested result fields:** Displayed build; explicit cold-launch and normal-boot
observations; `local/reliability-002/result.json`; observed loss/seeking/ready;
START result and rotating logs. Console/AP/loader details reused. This retry is
HARDWARE_PENDING; completed RELIABILITY-001 soak remains HARDWARE_PASS. Other
models, staged ASCII on hardware and the ten-cold-launch gate remain unverified.
