"""Generate a generic, artifact-scoped smoke check without changing active requests."""
import json
from build import ROOT, FIRM_NAME


def dependency_inventory():
    dependencies = json.loads((ROOT / 'dependencies.json').read_text())
    profiles = json.loads((ROOT / 'config/firmware-profiles.json').read_text())
    lines = ['| Component | Pinned revision | Use / license |',
             '| --- | --- | --- |']
    for name in ('open_agb_firm', 'libn3ds', 'fatfs',
                 'tf_psa_crypto', 'mbedtls', 'lvgl', 'lwip', 'wpa_supplicant', 'godmode9_reference'):
        entry = dependencies[name]
        lines.append(f"| {name} | `{entry['commit']}` | {entry['use']} {entry['license']} |")
    lines.append('\nRuntime firmware comes from the console: NAND by default, explicit SD blobs override it. '
                 'Reference fingerprint differences warn about compatibility; firmware and keys are not bundled.\n')
    for profile in profiles['profiles']:
        lines.extend([f"Profile `{profile['id']}`: SDIO `{profile['sdio_vendor']}:{profile['sdio_device']}`, "
                      f"chip `{profile['chip_id']}`, BMI `{profile['bmi_version']}` / type {profile['bmi_type']}.",
                      '\n| File | Reference bytes | SHA-256 |', '| --- | ---: | --- |'])
        for blob in profile['blobs']:
            lines.append(f"| {blob['name']} | {blob['size']} | `{blob['sha256']}` |")
    return '\n'.join(lines)


def request(m):
    return f'''# SMOKE-{m['build_id']} — HARDWARE_PENDING

This is the bundle's default smoke-check procedure. Packaging does not schedule
an operator run, replace the workspace's active request, or change prior results.
Use a separately prepared focused request when testing a particular change.

**Test ID:** SMOKE-{m['build_id']}.
**Question:** Can this exact build cold-start, connect, browse/download and shut
down cleanly with the operator's existing configuration?

**Source revision / dirty-tree patch digest:** {m['source_revision']}; dirty={m['dirty']}.
source.patch SHA-256 `{m['source_patch_sha256']}`.
Build-input SHA-256 `{m['build_input_sha256']}`.

**FIRM filename / byte size / SHA-256:** `{FIRM_NAME}` / {m['validation']['bytes']} /
`{m['validation']['sha256']}`.
**Build mode / embedded build ID:** {m['mode']} / `{m['build_id']}`.

**Dependencies / expected firmware profile and hashes:**
{dependency_inventory()}

**Changed since a known-good build:** Compare this bundle's source revision and
`source.patch` with the previous verified bundle. This generic request does not
assume a particular earlier build; `docs/RELEASE.md` summarizes support limits.

**Console and launch method:** Original or New 3DS XL / Luma3DS 13.4. Record the
model for this run. Fully power off, then chainload directly without visiting HOME Menu.
Earlier model coverage is scoped in docs/RELEASE.md; it does not validate this artifact.
**AP settings:** Existing working 2.4 GHz network; preserve its security and
paired DHCP/static-IP configuration. No AP changes or outage are required.

**SD files and permitted writes:** Deploy only `sd:/luma/payloads/{m['build_id']}.firm`.
Keep existing `sd:/3ds/firmftp/firmftp.ini`, private firmware and keys. Use a
backed-up SD on a trusted LAN. Configured file logs may append/rotate. This smoke
check needs no write unlock, FTP uploads, NAND writes or bootloader changes.

**Steps:**
1. From the checkout, deploy with:
   `python3 tools/prepare_sd.py --bundle dist/{m['build_id']} --sd-root /Volumes/Depth --reuse-config --keep-old`.
   Eject normally; cold-launch and verify the displayed build ID.
2. Wait for scanning, connection, IP readiness and FTP serving. Connect using an
   ordinary FTP client and the existing private port/credentials. Browse the
   {"SD card root" if m.get("fixed_sd_root") else "configured export root"} and download a non-secret file. Compare its SHA-256
   with a known local copy using `shasum -a 256 <file>` when available.
3. Choose Server > Power off to drain work and shut down. Confirm normal boot still works,
   then shut down normally and remount the SD if logs need collecting.

**Pass / failure checkpoints:** Successful login/listing/download plus clean
shutdown is a scoped smoke pass, not a full reliability or upload test. If not
ready within roughly one minute, record the build, last stage and error; the
application may keep retrying until START. Report unresponsive exit separately.
Do not publish credentials, private filenames, raw packet traces or firmware.

**Rollback:** Redeploy a verified known-good bundle using the same helper and
`--reuse-config`. Never replace boot.firm, remove mounted media or cut power
during a write. Old immutable bundles and scoped results remain on the host.

**Requested results:** Build ID, cold-launch procedure, connection/listing/download
outcome, optional file hashes/byte counts, safe shutdown and normal-boot result.
Use `result-template.txt`; share only sanitized diagnostics.
'''
