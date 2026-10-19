# NAND-003 — HARDWARE_PENDING

**Test ID / milestone:** NAND-003; explicit GM9 key database plus NAND firmware.

**Question or hypothesis:** Does the same build read the restored SD AES key
database, apply its applicable entry, and still load installed NWM from NAND?
NAND-002 already demonstrated this console's boot-initialized keys were sufficient.
This check tests explicit file loading, not that the restored key is necessary.

**Source revision / dirty-tree patch digest:** 58e87e14dd822ecf56b2e061de177d2ec46d2d94; dirty=True.
source.patch SHA-256 `4f707ece815ef47294168d9f163f5be3181b89a24cdd5a9e1cace21c58e664c2`.
Build-input SHA-256 `3fdc0c76980501560a67f782085ffb103e4e74b53b12fda63097adc9fa74e0ee`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 482304 /
`b3dcf2effd0994d8914b521e759ee354f7db34579610a9e395b4a742482bb8d2`.

**Build mode / embedded build ID:** debug / `firmftp-debug-3fdc0c769805`.
No rebuild or new deployment is needed; the existing SD payload is verified.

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



**Changed since last successful run:** Only the AES key database was restored
from its verified backup to `sd:/gm9/support/aeskeydb.bin`. The INI already selects
this path through `nand_keys_path`; it is unchanged. The payload and boot.firm
are unchanged. The SD firmware override remains moved aside. NAND-002's log
recorded NWM v11264, zero applied key entries, WPA2/DHCP and successful FTP browsing.

**Console and launch method needed:** Existing retail 3DS XL / Luma3DS 13.4.
One full power-off launch directly through Luma, without visiting HOME Menu first.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
No AP restart or soak required.

**Exact SD files and destinations:**
- Existing payload: `sd:/luma/payloads/firmftp-debug-3fdc0c769805.firm`.
- Existing private INI: `sd:/3ds/firmftp/firmftp.ini`.
- Restored key database: `sd:/gm9/support/aeskeydb.bin`; readback verified.
- Firmware remains at
  `sd:/3ds/firmftp/firmware/ar6014-nwm-11264.nand-001-backup-be207b3e6a75`.
  The original `ar6014-nwm-11264` lookup directory remains absent.
- Private restoration record/original INI: ignored `local/nand-001/` on the host.
  No key bytes or fingerprints belong in public test evidence.

**Preconditions and permitted writes:** Same backed-up/spare SD and trusted LAN.
No write unlock or upload required. NAND and key files are read-only; configured
SD logging remains enabled at DEBUG, with INFO display. Original firmware backup,
working payloads and normal boot are retained.

**Numbered launch and client-test steps:**
1. Eject normally and cold-launch the existing `firmftp-debug-3fdc0c769805` payload.
2. Confirm `Loaded Wi-Fi firmware from NAND (NWM v11264)` and FTP ready.
   DEBUG file logging should report `applied 1 key database entries`; the
   INFO screen need not display that developer-level line. It will be checked
   from the saved log after remounting.
3. Browse with Transmit and download an existing non-secret file if convenient.
   A zero applied-entry count does not pass the explicit key-file-loading check.
4. Press START for safe shutdown, confirm normal boot still works, and remount
   at `/Volumes/Depth` for log collection. Keep the firmware backup moved aside
   until the two test results have been reviewed.

**Expected on-screen stage sequence and pass condition:** NAND read/check/decrypt/
unpack/extract, radio/security/DHCP, and FTP ready. NAND source message plus one
applied entry in the DEBUG log; no new loading failure. Unchanged file contents
and successful safe shutdown. Other hardware or keys remain unverified.

**Timeout/failure checkpoints and what to photograph or save:** If startup stops,
record last stage and numeric Result. KEY DATABASE/ENCRYPTED KEY DATABASE errors
refer to the SD key file; MBR/KEYS refers to NAND decryption. Use START; never
remove mounted media or interrupt an active write. Keep raw logs/exception stacks
private. The host will collect and sanitize the log.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts/powers off.
To return to the former SD firmware setup, restore the firmware backup to its
original directory only if that destination is absent. The original private INI
is preserved locally for older payloads that reject `nand_keys_path`. Preserve
boot.firm and unrelated files. No NAND or bootloader changes are involved.

**Requested result fields:** Displayed build, explicit cold-launch procedure,
NAND source/NWM version, applied-key count from log, FTP readiness/browsing and
any download check, START shutdown and normal-boot result. Hardware results are
scoped to this run; NAND-002's zero-key success is retained separately.
