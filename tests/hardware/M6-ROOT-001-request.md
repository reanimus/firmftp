# M6-ROOT-001 / Configurable SD export — HARDWARE_PENDING

**Test ID / milestone:** M6-ROOT-001. One cold launch and disposable-file round trips.

**Question or hypothesis:** Does `export_root=sd:/` expose the SD root, show a WARN,
and preserve upload authorization and integrity under the new path mapping?

**Source revision / dirty-tree patch digest:** UNBORN; dirty=True.
source.patch SHA-256 `5ed4bb457e913926087a5185ef63e1c232ed57024c9ec1db8e2cf491fdba8915`.
Build-input SHA-256 `0e3d10a0c6989ba03d917d030e23507b5ca6f234d07fb0ab847167a9c9321d49`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 385024 /
`53bb391fed65a1e217ed22f1af829ad2788cc5f1254177a9513ff068429c0009`.

**Build mode / embedded build ID:** debug / `firmftp-debug-0e3d10a0c698`.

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



**Changed since last known-good build:** Configurable existing SD directory, including
SD root and configuration/payload directories at the operator's request. Sensitive
locations produce WARN, not rejection. Shared validation rejects malformed paths,
other volumes and ambiguous aliases. All storage operations use the configured
root. FatFs's existing origin-directory stat option is enabled for SD-root metadata.
Default remains `sd:/ftp/`; missing roots fail closed. No overwrite, local X unlock
and opt-in writes remain. Host setup/client tools understand the selected root.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Fully power off,
then launch directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 APs, 2.4 GHz WPA2/CCMP.
Leave network available and keep the host network interface unchanged during testing.

**Exact SD files and destinations (no secrets):**
- `firmftp.firm` → `sd:/luma/payloads/firmftp-debug-0e3d10a0c698.firm`.
- Private `sd:/3ds/firmftp/firmftp.ini`: only `export_root` changed to `sd:/`.
  Original bytes backed up privately at `local/export-root-deploy/original.ini`.
- Existing validated firmware and logging settings retained.
- Automatic `sd:/3ds/firmftp/events-0e3d10a0c698-<000..999>.log`.
- Unique SD-root fixture folder paired with `local/export-root-001/manifest.json`.
  New setup only: `python3 tools/ftp_client.py prepare --sd-root /Volumes/Depth --export-root sd:/ --host-dir local/export-root-001`.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN. The selected
root intentionally permits access throughout SD. Test writes stay inside the unique
fixture folder; automatic logs remain under 3ds/firmftp. Existing user files are
neither deleted nor overwritten. No NAND/network virtual drives are exposed.

**Numbered launch and client-test steps:**
1. Eject normally, cold-launch and verify `firmftp-debug-0e3d10a0c698`. Before unlocking writes,
   confirm the export root is `sd:/` and INFO service-ready shows the acquired IP.
   Expect one WARN about configuration/log/boot-file exposure before scanning.
2. Run `python3 tools/ftp_client.py run --manifest local/export-root-001/manifest.json --report local/export-root-001/result.json`.
   Enter private address/credentials at prompts. Keep writes locked until the client
   confirms rejection and asks you to press X. Follow its prompt and resume.
3. Expect PASS for hashes, empty/non-aligned/32 MiB files, no-overwrite, cancellation,
   concurrent transfers and control reconnect checks. No AP outage is requested.
4. START shuts down safely. Confirm normal boot, then remount the SD for review of
   the automatic log and confirmation that uploads landed in the SD-root fixture.

**Expected on-screen stage sequence and pass condition:** Radio → scan → WPA2 →
DHCP → FTP SERVING. Root INFO/WARN, correct client IP, client PASS and clean shutdown.
Warnings respect the configured log-level filter, as other messages do.

**Timeout/failure checkpoints and what to photograph or save:** Individual operations
have deadlines; service/reconnection have no overall time cap. On failure, preserve
the report and automatic log; L+R can append diagnostics. No A-save step. Never
remove mounted media or interrupt a write deliberately.

**Safe exit, recovery, and rollback steps:** START drains/syncs/closes, unmounts and
powers off; B stops service. For rollback, restore the saved original INI (older
builds require `sd:/ftp/`), then deploy `dist/firmftp-debug-be6472745a0b` with
`python3 tools/prepare_sd.py --bundle dist/firmftp-debug-be6472745a0b --sd-root /Volumes/Depth --reuse-config --keep-old`.
Leave disposable test folders for inspection; do not recursively delete SD contents.

**Requested result fields:** M6-ROOT-001; displayed build; cold-launch procedure;
root display and WARN; client report; START shutdown and unchanged normal boot.
Full M6 acceptance remains pending; this run targets the new export-root behavior.
