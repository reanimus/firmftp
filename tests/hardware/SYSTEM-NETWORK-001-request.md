# SYSTEM-NETWORK-001 — HARDWARE_PENDING

**Test ID / milestone:** SYSTEM-NETWORK-001; saved system Wi-Fi settings.

**Question or hypothesis:** Can the read-only NAND save reader select a saved
WPA2 network and its paired IP configuration, while an explicit INI SSID bypasses
saved-network loading? Hardware selection/layout remains unverified.

**Source revision / dirty-tree patch digest:** f1d9343acde125acb696b45551749d7294a9ecb4; dirty=True.
source.patch SHA-256 `802231696fa02e8bb4e6bb1bc25e7f3d81d0df16bc00be1e3b15c937416f19dc`.
Build-input SHA-256 `4dc2e5b0d5e7d24ae6b6a6bb7db37c19db6134214e3e9a01aa1d834ccdc1780d`.

**FIRM filename / byte size / SHA-256:** `firmftp.firm` / 495104 /
`b7b2b5734bad19da41afbc61d82a215b08bf2d21ea85ba711bdbba9367295424`.

**Build mode / embedded build ID:** debug / `firmftp-debug-4dc2e5b0d5e7`.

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



**Changed since known-good debug `56169cfa6dbd`:** Read-only system-save loader;
optional INI Wi-Fi fields; strongest compatible saved profile selection and paired
IP settings. No SSID means all INI Wi-Fi credential and IP values are ignored.
NAND writes/CMAC repair/other security modes remain unsupported. See
[implementation and limits](docs/SYSTEM-NETWORKS.md).

**Console and launch method needed:** Existing retail 3DS XL / Luma3DS 13.4.
Full power-off, direct Luma launch without visiting HOME Menu first.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz,
already saved in the console's System Settings. No AP restart, long outage or soak.
Only enabled WPA2/AES profiles are used; WEP/WPA/TKIP/open profiles are skipped.

**Exact SD files and destinations:**
- FIRM to `sd:/luma/payloads/firmftp-debug-4dc2e5b0d5e7.firm` using the verified helper.
- Private `sd:/3ds/firmftp/firmftp.ini`; preserve FTP credentials and other settings.
- Keep firmware and AES database at their existing paths; no file moves required.
- Back up the INI privately outside the exported SD directory. Remove the SSID
  assignment or leave it empty; do not add a second representation. Keep the
  existing INI IP fields to verify that they cannot override the saved profile.
- Enable `log_file=1`, ideally `log_file_level=debug` with display at `info`, if
  not already enabled. Keep the complete INI within 1536 bytes.

**Preconditions and permitted writes:** Backed-up/spare SD; trusted LAN. Deployment
writes the distinct project payload. The operator edits only the private INI.
The runtime writes configured logs; NAND is read-only. FTP browsing/download is
enough; no write unlock, bootloader change or key movement.

**Numbered launch and client-test steps:**
1. Back up/edit the private INI as above, then deploy:
   `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-4dc2e5b0d5e7 --sd-root /Volumes/Depth --reuse-config --keep-old`
   Eject normally and cold-launch the named payload; check its displayed ID.
2. Expect `Loaded ... saved network(s) from NAND`, scanning, and
   `Connecting using saved network slot ... (DHCP/static IPv4)`. Confirm the mode
   matches that saved system connection, independently of the retained INI IP
   fields. Note the selected slot and count; do not share the SSID or password.
3. At FTP ready, use the displayed address (it may differ from the old static
   address). Connect Transmit with the existing FTP port/credentials, list a
   directory and download one non-secret file. Compare with the original.
4. Press START for safe shutdown; confirm normal boot still works. Remount the
   SD and restore the original private INI. A short second launch of this same
   payload should use the explicit SSID/IP settings and emit no saved-network
   loading/selection messages. Browse, then START and remount for log collection.

**Expected on-screen stage sequence and pass condition:** SYSTEM NETWORKS,
firmware source, scanning, authentication, DHCP or STATIC IP CHECK, FTP ready.
Stages are DEBUG; saved count/selected slot/mode and ready address are INFO.
No unexpected error/hang; saved profile and explicit override both browse/download.
If more than one saved AP is visible, selection should prefer highest RSSI with
slot order breaking ties. A one-profile test does not establish physical roaming.

**Timeout/failure checkpoints and what to photograph or save:** An unreadable,
unsupported or corrupt save stops at FAIL SYSTEM NETWORKS with a numeric result.
400=save layout, 401=hash, 402=cancelled, 403=missing /config, 404=no usable profiles;
300-series errors are the existing NAND/key/filesystem errors. Record the stage
and result; do not export the NAND save or keys. If scanning/retrying continues
for about a minute with the saved AP available, record the last message and exit;
there is no total reconnection timeout. START remains available.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts. Never
remove mounted media or cut power during writes. Restore the private INI backup
before selecting the known-good `56169cfa6dbd` payload; it requires explicit Wi-Fi
settings. Preserve normal boot and old payloads. This bundle is not deployed.

**Requested result fields:** Displayed build; launch method; saved count/slot and
DHCP/static mode; whether INI IP fields were ignored; FTP browse/download comparison;
explicit override bypass result; last stage/error if any; safe shutdown/normal boot;
sanitized log path. No SSID, Wi-Fi/FTP key, raw NAND save or private address needed.
