"""Artifact-specific release-candidate handoff; prior hardware evidence stays scoped."""
from build import FIRM_NAME

DEPENDENCY_INVENTORY = """ open_agb_firm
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

"""


def request(m):
    return f'''# STATIC-IP-001 — HARDWARE_PENDING

**Test ID / milestone:** STATIC-IP-001; manual IPv4 configuration.

**Question or hypothesis:** Does the console serve FTP at the configured address,
without DHCP, after Wi-Fi authentication and address-conflict checking?

**Source revision / dirty-tree patch digest:** {m['source_revision']}; dirty={m['dirty']}.
source.patch SHA-256 `{m['source_patch_sha256']}`.
Build-input SHA-256 `{m['build_input_sha256']}`.

**FIRM filename / byte size / SHA-256:** `{FIRM_NAME}` / {m['validation']['bytes']} /
`{m['validation']['sha256']}`.

**Build mode / embedded build ID:** {m['mode']} / `{m['build_id']}`.

**Dependencies / expected firmware profile and hashes:** {DEPENDENCY_INVENTORY}

**Changed since known-good debug `3fdc0c769805`:** Manual IPv4 configuration,
strict native/host validation, lwIP static address-conflict detection, distinct
static status/warnings and recovery. DHCP remains the default. Omitting the
static gateway means 0.0.0.0, so only the local subnet is reachable. Host tests
cover both modes, routing, conflicts, FTP transfers and cleanup. Hardware pending.

**Console and launch method needed:** Existing retail 3DS XL / Luma3DS 13.4.
One full power-off launch directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
An unused LAN address reserved for this console or outside the DHCP allocation
pool, with the correct subnet mask. Use a client on the same subnet when no
static gateway is configured. No AP changes, long outage or soak required.

**Exact SD files and destinations:**
- FIRM to `sd:/luma/payloads/{m['build_id']}.firm` using the verified helper.
- Private INI at `sd:/3ds/firmftp/firmftp.ini`; preserve credentials and other settings.
- Keep the restored firmware and AES database in their normal locations.
- Back up the INI privately before editing. Set `ip_mode=static`, `ip_address`
  and `ip_netmask` to appropriate LAN values. Leave `ip_gateway` absent to test
  its zero default; set it to the LAN router if routed access is needed.
  Do not duplicate keys or use the documentation's example address blindly.

**Preconditions and permitted writes:** Backed-up/spare SD; trusted LAN. Deployment
writes the distinct project payload and edits only the explicitly selected INI.
The runtime may write configured logs. Read-only FTP browsing/download is enough;
no local write unlock, key movement, NAND writes or boot configuration changes.

**Numbered launch and client-test steps:**
1. After selecting the private static settings, deploy with:
   `python3 tools/prepare_sd.py --bundle dist/{m['build_id']} --sd-root /Volumes/Depth --reuse-config --keep-old`
   Eject normally and cold-launch the named payload. Check its displayed ID.
2. Expect `Checking configured static IPv4 address`, followed within about ten
   seconds after Wi-Fi authentication by FTP ready at the configured address.
   No DHCP server response is required. Connect Transmit to that address and the
   existing FTP port, list a directory and download a non-secret file. Compare
   its contents or SHA-256 with the original. Note whether gateway was omitted.
3. Press START for orderly sync/unmount/power-off, confirm normal boot, and
   remount the SD for log collection. Report startup/FTP/shutdown observations.
4. To return to DHCP, remove the three static address fields and set
   `ip_mode=dhcp` (or remove it). An optional second launch checks the unchanged
   DHCP path; no long soak is needed.

**Expected on-screen stage sequence and pass condition:** Firmware loading,
scanning/connecting/WPA2, STATIC IP CHECK, STATIC IP READY, FTP SERVING. Stage
names are DEBUG; the static check and ready address are INFO. The configured
address is used and browsing/download succeeds. No unexpected error or hang.

**Timeout/failure checkpoints and what to photograph or save:** Static checking
has a 25-second attempt deadline. A conflicting address produces a WARN and
normal reconnection retries; no silent DHCP fallback. Do not deliberately collide
with another LAN host for this test. Invalid INI settings stop at configuration
validation. Record build, last stage/error and log; sanitize private addresses.
START remains available. Never remove mounted media or cut power during writes.

**Safe exit, recovery, and rollback steps:** START; remount normally. Restore the
private INI backup before selecting the old payload, which rejects the new keys.
Keep existing payloads and boot.firm intact. This bundle has not been deployed.

**Requested result fields:** Displayed build, cold-launch procedure, whether the
gateway was omitted, whether the shown IP matched (no need to share it), startup
time, FTP listing/download comparison, log path, START shutdown and normal boot.
'''
