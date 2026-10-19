# NAND-001 — HARDWARE_PENDING

**Test ID / milestone:** NAND-001; first read-only NAND NWM loading check.

**Question or hypothesis:** Can this console read/decrypt its installed NWM,
select type-4 firmware, and reach normal FTP service without an SD blob override?

**Source revision / dirty-tree patch digest:** 58e87e14dd822ecf56b2e061de177d2ec46d2d94; dirty=True.
source.patch SHA-256 `f8579a37901442f859367de993a1821615c1654582aa516fbd0bba06a4e8c4e0`.
Build-input SHA-256 `be207b3e6a7569faf59e27acef0fd02cfa238c107cd27ec3b6aaced6a9bd77d0`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 482304 /
`96bda789164cf432ade2d57136a3ff5a303b7951e55019484b9f4c3684cb15c4`.

**Build mode / embedded build ID:** debug / `firmftp-debug-be207b3e6a75`.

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



**Changed since last known-good build:** Read-only private NAND volume, bounded
NWM/NCCH/TMD/decompression and type-4 pool extraction, optional GM9 AES key database
at the INI-overridable default path, and warning-only non-reference fingerprints.
The hardware-tested SD-firmware release remains `firmftp-release-5c794d7df4c4`.
This artifact has been deployed for the first run below; hardware results remain pending.

**Console and launch method needed:** Existing retail 3DS XL / Luma3DS 13.4.
One full power-off launch directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
No AP restart or long soak needed for this focused check.

**Exact SD files and destinations:**
- FIRM to `sd:/luma/payloads/firmftp-debug-be207b3e6a75.firm` using the verified helper.
- Keep `sd:/3ds/firmftp/firmftp.ini` and private credentials/settings.
- Optional own-console unencrypted GM9 `sd:/gm9/out/aeskeydb.bin`.
  Omission uses this path. To relocate it, set `nand_keys_path=sd:/your/keys.bin`.
  Do not send keys, OTP, bootrom, NAND images or firmware to chat.
- For this NAND test, preserve the existing blob directory by renaming
  `sd:/3ds/firmftp/firmware/ar6014-nwm-11264` to a fresh, unused
  `sd:/3ds/firmftp/firmware/ar6014-nwm-11264.nand-001-backup-be207b3e6a75` on the mounted card.
  Stop if the backup name already exists; do not overwrite or delete it.
  All four override filenames must be absent from the original directory.

**Preconditions and permitted writes:** Backed-up/spare SD; trusted LAN. The
payload only reads NAND and keys. SD writes are bounded configured logs; no FTP
write unlock or upload is required. Keep the known-good payload and blob backup.
Missing key files retain boot-initialized keys; malformed/present unreadable files
fail visibly. No NAND write unlock, boot change or deliberate power interruption.

**Numbered launch and client-test steps:**
1. Preparation is complete: the verified payload is deployed, existing payloads
   retained, and both inputs moved aside as detailed below. Eject normally.
2. Cold-launch the named payload. Confirm its build ID. Look for
   `Loaded Wi-Fi firmware from NAND (NWM v...)`, then FTP ready with an IP.
   `Loaded Wi-Fi firmware from SD override` means this did not exercise NAND.
3. Connect with Transmit, list a directory and download one existing non-secret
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

## Requested two-pass key test

The operator requested two separate cold launches of the same artifact:

1. **Boot-initialized keys:** temporarily move both the active SD firmware
   override directory and the configured AES key database away from their lookup
   paths. Preserve their contents and exact original paths for restoration.
   Expect the INFO NAND source message; DEBUG should report zero key database
   entries applied. Browse/download, then START shutdown and remount the card.
2. **Explicit keys:** after collecting the first run, restore only the AES key
   database to its configured path. Leave the SD firmware override moved aside.
   Cold-launch again and require the NAND source message plus a positive count
   of applied key database entries in DEBUG diagnostics. A successful NAND load
   with zero entries does not establish explicit key loading. Browse/download,
   then START shutdown and remount for collection.

After the two runs, restore the original SD firmware override if desired. No
key data or key fingerprints belong in public evidence. Use a narrow FTP root or
a non-secret download fixture; the test does not require reading the backup
files over FTP. Preparation for pass 1 is complete; the console runs are pending.

### Prepared SD state for pass 1

- Payload: `sd:/luma/payloads/firmftp-debug-be207b3e6a75.firm`; readback verified.
- The actual key database was in `gm9/support`, not `gm9/out`. The INI now sets
  `nand_keys_path=sd:/gm9/support/aeskeydb.bin`; all other values are preserved.
- Keys moved to `sd:/gm9/support/aeskeydb.bin.nand-001-backup-be207b3e6a75`.
- Firmware directory moved to
  `sd:/3ds/firmftp/firmware/ar6014-nwm-11264.nand-001-backup-be207b3e6a75`.
- Both lookup locations are absent, both backups verified unchanged, and
  `boot.firm` plus all prior payloads are unchanged. INFO display and DEBUG
  file logging were already configured and remain so.
- Private restoration metadata and the original INI are under ignored
  `local/nand-001/`; no key material is stored in public evidence.

After pass 1, shut down with START and remount the card. Collect its log before
restoring only the keys to `gm9/support/aeskeydb.bin`. Leave firmware moved aside
for pass 2. The database contains one applicable unencrypted entry, so expect a
positive applied-entry count on pass 2. This proves the explicit loading path;
it does not prove that boot-initialized keys were insufficient.
