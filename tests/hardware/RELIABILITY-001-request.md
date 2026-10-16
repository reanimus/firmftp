# RELIABILITY-001 — HARDWARE_PENDING

**Test ID / milestone:** RELIABILITY-001; integrated 30-minute mixed transfers and brief AP-loss recovery.

**Question or hypothesis:** Does the current FIRM sustain concurrent binary/ASCII
transfers, cancellations and client reconnects for 30 minutes, then recover from
an observed AP loss with old sessions invalidated, writes relocked and verified
read/write integrity after local re-unlock?

**Source revision / dirty-tree patch digest:** FIRM source UNBORN,
dirty=True; archived source.patch SHA-256 `328b76a975ce1bb85d2df5e5b8d80f78cb597737c8f6a125f86e1658fe8e2b37`;
FIRM build-input SHA-256 `b7166b1b6a07f057410d21fd042243b10133f1db8b574106086fc66f2e9d1788`. The new host-only runner and
its two extended helper clients are separate from that immutable FIRM bundle:
client-file-index SHA-256 `75eb5d6c3ae8535af364c769e84b0d15740d6c0960f0f2f7a0a6131b69d36899` (SHA-256 of sorted JSON filename/hash index).
Their exact hashes accompany `dist/reliability-client-75eb5d6c3ae8`.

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





**Changed since last known-good build:** No native changes or redeployment.
The deployed, logging-tested b7166b1b6a07 is retained. The new Python runner reuses
the ASCII and binary cancellation/integrity clients concurrently beneath one
exclusively created parent directory. It handles interrupted direct uploads as
retained prefixes, unlike the older staged-only reliability procedure.
782 native input hashes match the packaged source. Host process restart exercises
client recovery logic only; it does not establish physical AP recovery.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Fully power
off, then launch directly through Luma without visiting HOME Menu. This is one
cold launch, not completion of the separate ten-launch acceptance target.

**AP/security/channel settings needed:** Existing two Omada EAP660 APs,
WPA2-CCMP / 2.4 GHz on the console. Keep the host network interface stable.
After the soak, briefly restart the serving AP and actually observe network
loss/seeking followed by FTP ready. Another AP may keep connectivity alive: if
no loss is observed, do not report that phase as a recovery pass. No deliberate
multi-minute outage is needed; restore availability as soon as loss is observed.

**Exact SD files and destinations (no secrets):**
- Existing `sd:/luma/payloads/firmftp-debug-b7166b1b6a07.firm`; already verified.
- Existing validated firmware and `sd:/3ds/firmftp/firmftp.ini`.
- Existing `max_sessions=5`, `upload_mode=direct`, `allow_writes=1`, `log_file=1`,
  `log_display_level=info`, `log_file_level=debug`. Preserve all other settings.
- The client creates `/firmftp-reliability-<12 hex digits>/` inside the FTP root.
  Each worker creates a unique child there and deletes only its own exact files
  and empty child directory on success. A failed child remains for inspection.
- Logs rotate normally (current limit 1 MiB/file, eight files). The parent,
  `sentinel.bin` and any direct `ap-interrupted.bin` remain for SD readback.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN, enough
free space for bounded fixtures plus logs. Current simultaneous fixtures remain
under 16 MiB, independent of soak length; completed child directories are removed
as the test runs. Repeated writes do not accumulate another set each round.
No recursive deletion, card-fill, NAND/boot writes or intentional power loss.
Close Transmit and other FTP clients to leave the three runner sessions available.
Python 3.9+ and the standard library suffice; no new packages or credentials in commands.

**Numbered launch and client-test steps:**
1. Safely eject the SD, cold-launch the identified payload, wait for FTP ready.
   Confirm INFO display / DEBUG file, then press X to unlock writes.
2. From `/Users/animus/Developer/3ds-ftp-firm`, run:

   ```sh
   python3 tools/reliability_client.py --seconds 1800 --workers 3 --upload-mode direct --recover --build-id firmftp-debug-b7166b1b6a07 --report local/reliability-001/result.json
   ```

   IP/username/password are prompted privately. Use a new report path if retrying.
   Help: `python3 tools/reliability_client.py --help`.
3. Leave the console powered on during the 30-minute mixed phase. The client
   prints progress about every 30 seconds between completed rounds. Workers
   alternate binary upload/readback with same-session Telnet ABOR and orderly
   QUIT/reconnect, and ASCII conversion/readback with binary resume. Every
   completed job checks content integrity; malformed/type refusal probes are
   intentional. Both kinds run in every round with three simultaneous workers.
   A complete final round may extend the phase slightly beyond 30 minutes.
4. At the readiness prompt, return when ready to restart the AP. The client opens
   a small upload only after this confirmation. Restart the serving AP promptly,
   observe loss/seeking, then wait for FTP ready / writes locked. Confirm `yes`
   only if that sequence occurred; enter a changed IPv4 privately if needed.
5. The client verifies that the old control connection closed, the new session
   refuses writes, the sentinel is intact, and the interrupted direct upload is
   an exact prefix. When prompted, press X again. Binary and ASCII integrity,
   cancellation and reconnect checks then run once more.
6. On PASS or FAIL, press START for safe shutdown. Confirm normal boot still works,
   then remount the SD at /Volumes/Depth. Return the report and observations.
   Leave the disposable parent and rotating logs for collection.

**Expected on-screen stage sequence and pass condition:** Config/radio/security,
DHCP, FTP ready, local unlock, transfer activity; after the brief loss, seeking /
scanning / connecting, FTP ready / locked, local re-unlock, more transfers, shutdown.
INFO cancellation notices and protocol refusal checks are intentional. Final report
must be PASS, `thirty_minute_soak=true`, and include successful AP teardown,
recovery lock/data and post-recovery integrity checks. The log must corroborate
actual link loss/recovery, clean teardown and detailed exit resource counters.
A client pass alone does not prove correct console input/scrolling or normal boot.

**Timeout/failure checkpoints and what to photograph or save:** Stop on FAIL;
report checkpoints preserve completed rounds and at most 32 recent job details.
Socket inactivity limits are 30 seconds for runner operations and 60 seconds for
helper operations. The AP-loss phase requires old-control EOF/reset, not just a
426 reply or a timeout. Do not continue to retry after unexpected I/O/hash failure.
A generic interruption or Ctrl-C is a failing result; retain report and files.
Record build/stage/error for console failure. START remains available while seeking
Wi-Fi. Do not remove the card while powered on or during writes.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts/powers off.
Current artifact remains in `dist/firmftp-debug-b7166b1b6a07`; no update is needed.
Earlier known-good `2373ac09d50e` remains on the host; remove log_display_level and
log_file_level from INI before using that older strict parser. Preserve boot.firm
and unrelated payloads/files. Do not delete project temporary-looking files blindly.

**Requested result fields:** Displayed build ID; explicit cold-launch and normal
boot observations; `local/reliability-001/result.json`; whether loss/seeking and
recovery were observed; responsiveness under load; START result; rotating logs.
Console/AP/loader details reused. Native soak and recovery remain HARDWARE_PENDING.
Staged-mode ASCII, other models and the ten-cold-launch gate are separate coverage.
