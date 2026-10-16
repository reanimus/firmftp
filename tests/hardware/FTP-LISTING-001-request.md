# FTP-LISTING-001 — HARDWARE_PENDING

**Test ID / milestone:** FTP-LISTING-001; literal listing and storage error compatibility.

**Question or hypothesis:** Do single-file LIST/NLST, directory permissions and
old-year/recent-time listing dates work with native FAT metadata while keeping
literal filenames, accurate MLSD timestamps and intact file contents?

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `d4ceec346aacd4daf37a685e01d7a8830ad58bf4d76cc3c4e8223a5b513933ce`.
Build-input SHA-256 `b043b4ce6a646790aba17314fc55166655d127e36b95ae94e716dbd31a47c7f4`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 402432 /
`901ac54464cf9cfe91675792b5bd5e3c8b355f41e192dccccdbc0393c3a9d915`.

**Build mode / embedded build ID:** debug / `firmftp-debug-b043b4ce6a64`.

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



**Changed since last known-good build:** Since 02a4ca9adf06: single-file LIST/NLST,
traversable directory modes, write bits reflecting local unlock/FAT read-only,
recent HH:MM versus old/future YYYY dates, and 451 for unexpected STAT/OPEN/DIROPEN
storage failures. LIST options remain unsupported. No radio, upload semantics,
INI schema or session-capacity changes. ASCII conversion/pipelining remain deferred.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4; full power
off, launch directly through Luma without HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
Keep AP and host network interface stable. No outage or prolonged soak.

**Exact SD files and destinations (no secrets):**
- `sd:/luma/payloads/firmftp-debug-b043b4ce6a64.firm` from the matching bundle.
- Existing firmware and `sd:/3ds/firmftp/firmftp.ini`, preserved.
- Keep existing direct uploads, allow_writes=1, log_file=1 and log_level=info.
- Client creates one unique `firmftp-listing-<id>` folder inside the FTP root.

**Preconditions and permitted writes:** Backed-up/spare SD and trusted LAN;
press X to unlock writes. Only disposable files in that new folder and the usual
rotating logs. No recursive deletion, card-fill or intentional power interruption.

**Numbered launch and client-test steps:**
1. Deploy the compiled bundle while the card is mounted:
   `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-b043b4ce6a64 --sd-root /Volumes/Depth --reuse-config`
   Safely eject, cold-launch the displayed build and wait for FTP ready.
2. Press X. From `/Users/animus/Developer/3ds-ftp-firm`, run:
   `python3 tools/ftp_listing_client.py --report local/ftp-listing-001/result.json`
   Enter address/credentials only at its private prompts. Use a fresh report path.
3. Expect six PASS checks covering fixture creation, single-file LIST/NLST,
   directory permissions/literal paths, old timestamp/MLSD, missing-target recovery,
   and readback/cleanup. Only a 4,113-byte fixture in the unique directory is written.
   The old timestamp is applied only to that disposable file. The report records
   whether the initial timestamp displayed HH:MM; an invalid RTC falls back to year.
4. Press START, confirm safe shutdown and normal boot, then remount SD.
   Return the report and console log. Photos are optional on a normal pass.

**Expected on-screen stage sequence and pass condition:** Config/radio/security,
DHCP, FTP ready, local write unlock. File listing reports the right size/name;
folder listing has traversal/write bits after unlock. Missing targets and MLSD
on a regular file return 550, then NOOP and fresh listings still work. Readback
matches SHA-256 and cleanup removes only the uniquely created test directory.
Storage error injection and locked/read-only modes are covered on the host;
do not induce physical media faults on the console.

**Timeout/failure checkpoints and what to photograph or save:** Socket operations
have 60-second deadlines. Stop on FAIL and retain the generated folder/report.
If startup fails, record build/stage/result. START remains available while seeking
Wi-Fi. Do not remove the card while powered on or during writes.

**Safe exit, recovery, and rollback steps:** START drains storage and shuts down.
Known-good bundle `dist/firmftp-debug-02a4ca9adf06` remains available; payload
SHA-256 `10af1e454e406d1ed48f2f266d3c4a0dd4b395735d23cedf9fc764f59d5cdbd8`.
It uses the same INI schema. Preserve boot.firm and unrelated payloads/files.

**Requested result fields:** Displayed build ID, cold-launch confirmation,
result.json, console log, shutdown and normal-boot observations. Existing console,
loader and AP record reused. Native behavior remains HARDWARE_PENDING until run.
