"""Artifact-specific release-candidate handoff; prior hardware evidence stays scoped."""
from build import FIRM_NAME
from m4_request import request as prior_request


def request(m):
    # Reuse the pinned dependency/profile inventory, not the historical procedure.
    prior = prior_request(m)
    dependencies = prior.split('**Dependencies / expected firmware profile and hashes:**', 1)[1].split('**Changed since last known-good build:**', 1)[0]
    dependencies = dependencies.replace('MbedTLS 3.6.5 SHA-1/AES-128/CTR_DRBG from\nAndroid3DS 3227b806deb5bd1a3ba1a03fb4fc94a5bab23162, Apache-2.0 choice;', 'MbedTLS 3.6.5 SHA-1/AES-128/CTR_DRBG at official commit\ne185d7fd85499c8ce5ca2a54f5cf8fe7dbe3f8df, Apache-2.0 choice; selected files\nidentical to the original Android3DS import;')
    return f'''# RELEASE-CHECK-001 — HARDWARE_PENDING

**Test ID / milestone:** RELEASE-CHECK-001; release-candidate smoke check.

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

**Changed since last known-good build:** Release documentation and evidence
consolidation, current handoff, corrected host recovery client, explicit release
packaging target and directly accessible sanitized evidence in bundles. Native
source, selected library contents, patches and CPU/linker settings are unchanged from
b7166b1b6a07. Dependencies now use pinned submodules and verified generated
subsets; see docs/DEPENDENCIES.md. New build identity reflects the host tooling/README changes; release
mode has different compiler flags from the hardware-tested debug binary.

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
   `python3 tools/reliability_client.py --seconds 0 --workers 3 --upload-mode direct --build-id {m['build_id']} --report local/release-check-001/result.json`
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
