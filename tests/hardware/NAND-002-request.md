# NAND-002 — HARDWARE_PENDING

**Test ID / milestone:** NAND-002; retry the boot-initialized-key NAND load.

**Question or hypothesis:** Can this console read/decrypt its installed NWM,
select type-4 firmware, and reach normal FTP service without an SD blob override?

**Source revision / dirty-tree patch digest:** 58e87e14dd822ecf56b2e061de177d2ec46d2d94; dirty=True.
source.patch SHA-256 `4f707ece815ef47294168d9f163f5be3181b89a24cdd5a9e1cace21c58e664c2`.
Build-input SHA-256 `3fdc0c76980501560a67f782085ffb103e4e74b53b12fda63097adc9fa74e0ee`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 482304 /
`b3dcf2effd0994d8914b521e759ee354f7db34579610a9e395b4a742482bb8d2`.

**Build mode / embedded build ID:** debug / `firmftp-debug-3fdc0c769805`.

**Dependencies / expected firmware profile and hashes:**  open_agb_firm
401c3dff900f658d3edf77ababcfaf5dca54a0a8; libn3ds
ccbb6a94d60bea2e6a1901263251636b192bad3f; FatFs
1cb54bc00235c93b33c76b0de4267bc10015562d; TinyCrypt SHA-256
cf24c907a61c01bc2c4e1ee0ae24457c27a840a2; MbedTLS 3.6.5 SHA-1/AES-128/CTR_DRBG at official commit
e185d7fd85499c8ce5ca2a54f5cf8fe7dbe3f8df, Apache-2.0 choice;
lwIP 2.2.1 commit77dcd25a72509eb83f72b033d219b1d40cd8eb95, BSD-3-Clause,
NO_SYS=1 raw API, IPv4/UDP/DHCP/ARP/ACD/ICMP/TCP. Calico/Linux are protocol references. Linked hostap/wpa_supplicant
9c6ac75f731cf64f7b91af95325caa1a49f9676e is BSD-3-Clause. Imported-file hashes, notices,
compiler/linker/packager identities and native CPU/ABI/map checks accompany the bundle.

Runtime profile **ar6014-nwm-11264**: SDIO0271:0201, chip0d000001,
BMI2300006f/type2, WMI230000eb/fields2/3/PHY2. NAND NWM is the default source;
explicit SD files under `sd:/3ds/firmftp/firmware/ar6014-nwm-11264/` override it.
Reference fingerprints (differences warn, not reject):

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| database.bin | 488 | 58da8ad2fea337e962d372f63fba639ec4b2bc9c6d5d812e00fa920304d59e03 |
| main_type4.bin | 42475 | 99eefbd87d843bef410f954c97eb9d1ec15d60aa2baf680849b12a33bf33d70b |
| stub_code.bin | 790 | c9605f17190be86b6a7aa54cc474b05992b3a91f9ea9801d4e2cf54827fa17ea |
| stub_data.bin | 56 | 3487dcfde4fc771a7a5daa2ad8a3ff345b66bf048eb4e661cfa82d070c6d2d5d |


NAND/AES/key database reference: GodMode9 f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2;
adapted AES sequence GPL-3.0, licenses/godmode9.txt. No keys or blobs bundled.

Default Linux 6x10 font from the pinned libn3ds snapshot, unchanged; provenance
hashes are in libraries/libn3ds.upstream.json. No separate font dependency.



**Changed since failed NAND-001 (`be207b3e6a75`):** Allow the leading partition
at sector zero, matching GodMode9's NCSD validation. Preserve overlap and both
physical/header size bounds. A new synthetic TWL/FIRM/CTRNAND regression covers
this case and malformed extents. The earlier error was NCSD result 302, before
NAND decryption; a successful retry still needs physical confirmation.

**Changes carried forward from the known-good SD build:** Read-only private NAND volume, bounded
NWM/NCCH/TMD/decompression and type-4 pool extraction, optional GM9 AES key database
at the INI-overridable default path, and warning-only non-reference fingerprints.
The hardware-tested SD-firmware release remains `firmftp-release-5c794d7df4c4`.
This retry artifact is deployed with verified readback; its hardware result is pending.

**Console and launch method needed:** Existing retail 3DS XL / Luma3DS 13.4.
One full power-off launch directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
No AP restart or long soak needed for this focused check.

**Exact SD files and destinations:**
- FIRM to `sd:/luma/payloads/firmftp-debug-3fdc0c769805.firm` using the verified helper.
- Keep `sd:/3ds/firmftp/firmftp.ini` and private credentials/settings.
- The existing INI points `nand_keys_path` at `sd:/gm9/support/aeskeydb.bin`.
- Both lookup inputs are already moved aside for the first test. Preserve:
  `sd:/gm9/support/aeskeydb.bin.nand-001-backup-be207b3e6a75` and
  `sd:/3ds/firmftp/firmware/ar6014-nwm-11264.nand-001-backup-be207b3e6a75`.
  Do not restore them before this retry. Original INI and private restoration
  metadata are retained under ignored `local/nand-001/`.
- After this boot-key test, collect the log, then restore only the key database
  for a separate cold launch with explicit keys. Leave firmware moved aside.

**Preconditions and permitted writes:** Backed-up/spare SD; trusted LAN. The
payload only reads NAND and keys. SD writes are bounded configured logs; no FTP
write unlock or upload is required. Keep the known-good payload and blob backup.
Missing key files retain boot-initialized keys; malformed/present unreadable files
fail visibly. No NAND write unlock, boot change or deliberate power interruption.

**Numbered launch and client-test steps:**
1. Deploy when ready:
   `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-3fdc0c769805 --sd-root /Volumes/Depth --reuse-config --keep-old`
   The helper preserves your INI and backups. Confirm both lookup paths remain
   absent; do not rename the backups again. Eject normally.
2. Cold-launch the named payload. Confirm its build ID. Look for
   `Loaded Wi-Fi firmware from NAND (NWM v...)`, then FTP ready with an IP.
   `Loaded Wi-Fi firmware from SD override` means this did not exercise NAND.
3. DEBUG file logging should report zero applied key database entries.
   Connect with Transmit, list a directory and download one existing non-secret
   file. Confirm the downloaded contents match the original. No upload required.
4. Press START to close/sync/unmount and power off. Confirm normal boot still
   works; remount at `/Volumes/Depth` for log collection.

**Expected on-screen stage sequence and pass condition:** FW SOURCE, FW NAND OPEN,
FW NAND READ, FW CONTENT CHECK, FW NCCH DECRYPT, FW CODE UNPACK, FW TYPE4 EXTRACT,
then radio/security/DHCP and FTP service. Stage details are DEBUG; the NAND source
message is INFO. One advisory compatibility WARN is allowed for a different blob
set. No error, hang or SD regression; listing/download and clean shutdown work.

**Timeout/failure checkpoints and what to photograph or save:** NAND operations
have four-second/read-count limits; AES has a 250 ms limit. If startup stops,
record the last stage, readable error and numeric Result. In particular MBR/KEYS
suggests failed NAND decryption, while KEY DATABASE/ENCRYPTED KEY DATABASE refers
to the SD dump format. Do not share key data or raw exception stacks. START should
remain available while requests drain. Do not remove mounted media or cut power
during writes. AP absence continues scanning until exit, as before.

**Safe exit, recovery, and rollback steps:** Use START. With the SD safely mounted,
restore the blob backup to its original directory (only if that destination is
absent), and select the preserved known-good release. If you added
`nand_keys_path`, remove that new setting before using an older payload that
rejects unknown INI keys. Never replace boot.firm or alter unrelated files.

**Requested result fields:** Displayed build/mode, explicit cold-launch procedure,
NAND versus SD source line, NWM version, last stage/error/elapsed time, listing and
download result, optional console log, START shutdown and normal-boot result.
Hardware remains pending; host mocks do not verify physical NAND/AES access.

**Deployment complete:** `firmftp-debug-3fdc0c769805.firm` is on the SD card.
Both inputs remain moved aside, and the private INI, boot.firm and prior payloads
are unchanged. Step 1 deployment has already been performed; eject normally and
start with the cold launch. Do not restore AES keys for this retry.
