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

"""


def request(m):
    dependencies = DEPENDENCY_INVENTORY
    return f'''# READABILITY-001 — HARDWARE_PENDING

**Test ID / milestone:** READABILITY-001; C/C++ readability cleanup smoke check.

**Question or hypothesis:** Does this exact packaged artifact cold-launch, serve
ordinary clients and verified binary/ASCII transfers, then shut down normally?
The completed 30-minute soak and AP recovery on b7166b1b6a07 remain valid evidence
for that debug artifact; they are not fabricated passes for this new binary.

**Source revision / dirty-tree patch digest:** {m['source_revision']}; dirty={m['dirty']}.
source.patch SHA-256 `{m['source_patch_sha256']}`.
Build-input SHA-256 `{m['build_input_sha256']}`.

**FIRM filename / byte size / SHA-256:** `{FIRM_NAME}` / {m['validation']['bytes']} /
`{m['validation']['sha256']}`.

**Build mode / embedded build ID:** {m['mode']} / `{m['build_id']}`.
Release uses LTO/NDEBUG; debug retains extra runtime checks. Their hardware
results must be recorded separately even with a shared source identity.

**Dependencies / expected firmware profile and hashes:**{dependencies}

**Changed since last known-good build:** Apply the checked-in clang-format style
to project-owned C/C++; expand owner, buffer and length names; document API
lifetimes, completion and recovery contracts. Add formatter checks to CI. Pinned
upstream sources, compiler standards, protocol/configuration formats and runtime
behavior are intended to remain unchanged. Hardware-tested release
`firmftp-release-5c794d7df4c4` remains the rollback baseline. This artifact has not
yet run on hardware and has not been deployed automatically.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4; full power
off, launch directly through Luma without HOME Menu. This request is one launch.
The original ten-launch record can accumulate during ordinary use; do not repeat
ten launches now or claim the target from an unspecified completion response.

**AP/security/channel settings needed:** Existing Omada EAP660 / WPA2-CCMP 2.4 GHz.
No AP restart or prolonged soak requested. Address changes are normal recovery,
not a separate release gate. Connect clients to the address displayed by the FIRM.

**Exact SD files and destinations (no secrets):**
- Bundle `{FIRM_NAME}` to `sd:/luma/payloads/{m['build_id']}.firm`.
- Existing validated firmware and `sd:/3ds/firmftp/firmftp.ini`.
- Preserve existing credentials, export root, upload mode, timezone and log settings.
  For this write check use the existing `upload_mode=direct`, `allow_writes=1`,
  `max_sessions=5`; writes still require X each boot. These are the operator's
  existing test settings, not public configuration defaults.
- One new `/firmftp-reliability-<12 hex digits>/` within the configured FTP root;
  bounded rotating logs under `sd:/3ds/firmftp/`.

**Preconditions and permitted writes:** Backed-up/spare SD, trusted LAN, room for
less than 16 MiB of simultaneous disposable fixtures plus bounded logs. Close
other FTP clients before the scripted check. Cleanup removes only exact owned
files and empty child directories; the sentinel/parent remain for SD readback.
No recursive deletion, card-fill, NAND/boot changes or deliberate power loss.
Python 3.9+ standard library suffices; no credentials in commands.

**Numbered launch and client-test steps:**
1. When ready to test, from the repository root deploy the verified artifact:
   `python3 tools/prepare_sd.py --bundle dist/{m['build_id']} --sd-root /Volumes/Depth --reuse-config --keep-old`
   From an extracted bundle use `python3 prepare_sd.py --bundle . --sd-root /Volumes/Depth --reuse-config --keep-old`.
   Keep the known-good payload for this first candidate check. Safely eject, then
   launch the new named payload directly through Luma from full power-off.
2. Confirm build ID, wait for FTP ready, and browse with Transmit. Verify readable
   logs and responsive input. Disconnect Transmit, then press X to unlock writes.
3. From the repository root run:
   `python3 tools/reliability_client.py --seconds 0 --workers 3 --upload-mode direct --build-id {m['build_id']} --report local/readability-001/result.json`
   From an extracted bundle run `python3 reliability_client.py` with the same
   arguments and a fresh report path. IP/credentials are prompted privately.
   Zero seconds runs one brief concurrent round, not a 30-minute soak.
4. On PASS or FAIL use START to drain/sync/unmount/power off. Confirm normal boot
   still works, then remount SD at /Volumes/Depth for log and sentinel collection.

**Expected on-screen stage sequence and pass condition:** Config/radio/security,
DHCP, FTP ready at the displayed address, client login/listing, local unlock,
verified transfers and normal shutdown. Client result PASS with three completed
jobs, `thirty_minute_soak=false`, `recovery=NOT_RUN`. No unexplained ERROR or file
log failure. Displayed identity must match this artifact.

**Timeout/failure checkpoints and what to photograph or save:** Startup keeps
seeking if the AP is unavailable; START remains available. Runner socket inactivity
limit is 30s, helper limit 60s. Stop on failed integrity or I/O; retain report and
files, record build/stage/error. A photo is only needed when the text cannot be
reported. Do not remove mounted media or cut power during writes. Raw exception
stack dumps can contain secrets; sanitize before sharing publicly.

**Safe exit, recovery, and rollback steps:** START drains/syncs/unmounts and powers
off. Known-good `firmftp-debug-b7166b1b6a07` remains compatible with the existing
INI and is preserved by --keep-old. Its FIRM SHA-256 is
`229e829e9cd62babb576d4d4777e26239300dc361e0ee839c029ca690a3cd883`.
Host bundle: `dist/firmftp-debug-b7166b1b6a07`. Preserve boot.firm and unrelated files.

**Requested result fields:** Displayed build/mode; explicit cold-launch procedure;
client report, Transmit browse observation, console log, START and normal-boot
result. Reuse console/AP/loader record. This new artifact is BUILD_VERIFIED and
HARDWARE_PENDING until actually run. Prior passes are indexed in docs/RELEASE.md.
'''
