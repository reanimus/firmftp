"""Artifact-specific upstream supplicant / read-only FTP handoff."""
from build import FIRM_NAME
from m3_request import request as prior_request

def request(m):
    prior=prior_request(m)
    dependencies=prior.split('**Dependencies / expected firmware profile and hashes:**',1)[1].split('**Changed since last known-good build:**',1)[0]
    dependencies=dependencies.replace('Calico/Linux/hostap are pinned\nprotocol references, not linked runtimes.', 'Calico/Linux are protocol references. Linked hostap/wpa_supplicant\n9c6ac75f731cf64f7b91af95325caa1a49f9676e is BSD-3-Clause.')
    return f'''# M4-007 / Default libn3ds console font — HARDWARE_PENDING

**Question or hypothesis:** Are the restored libn3ds Linux 6x10 bitmap glyphs legible
and correctly aligned in the normal status and log screens? The renderer keeps
53 columns by 24 rows. M4-005 already passed four-bit FTP at 454.4 KiB/s; this
font-only candidate requires a visual/exit check, not another large-file transfer.

**Source revision / dirty-tree patch digest:** {m['source_revision']}; dirty={m['dirty']}.
source.patch SHA-256 `{m['source_patch_sha256']}`.
Build-input tree SHA-256 `{m['build_input_sha256']}`.

**FIRM filename / byte size / SHA-256:** `{FIRM_NAME}` / {m['validation']['bytes']} /
`{m['validation']['sha256']}`.

**Build mode / embedded build ID:** {m['mode']} / `{m['build_id']}`.

**Dependencies / expected firmware profile and hashes:**{dependencies}
Default Linux 6x10 font from the pinned libn3ds snapshot, unchanged; provenance
hashes are in libraries/libn3ds.upstream.json. No separate font dependency.

**Changed since last known-good build:** Restore the default libn3ds font include.
Remove the local font override and Proggy source/generator/dependency. Relative
to M4-005 only glyphs change in target code; relative to M4-006 this replaces
Proggy Tiny with the donor font. Radio, WPA, four-bit/4.19 MHz SDIO, FTP,
exception handling and screen geometry remain unchanged.

**Console and launch method needed:** Existing 3DS XL, Luma3DS 13.4. Fully power
off, launch directly through Luma without visiting HOME Menu.

**AP/security/channel settings needed:** Existing Omada EAP660, WPA2/CCMP,
2.4 GHz with optional PMF; preserve private Wi-Fi settings.

**Exact SD files and destinations:**
- `{FIRM_NAME}` → `sd:/luma/payloads/firmftp-{m['build_id']}.firm`.
- Keep private sd:/3ds/firmftp/m3.ini, m3-psk.txt, m4.ini, firmware blobs and fixture.
- Keep sd:/ftp/ and existing m4-fixtures-cf3d4b851e74/ unchanged.
- New console log: `sd:/3ds/firmftp/m4-{m['build_input_sha256'][:12]}-<n>.log`.

**Preconditions and permitted writes:** Existing backed-up/spare SD and trusted
LAN. FTP writes remain OFF. Only installation and local A/save-log writes are
permitted. No NAND/boot changes, fixture regeneration or remote file writes.

**Numbered launch and client-test steps:**
1. If not already deployed, install the verified bundle:
   `python3 tools/prepare_sd.py --bundle dist/{m['build_id']} --sd-root /Volumes/Depth --reuse-config`
2. Eject normally, insert into the powered-off console and cold-launch
   `firmftp-{m['build_id']}`. Confirm the displayed build identity.
3. Wait for FTP SERVING. Check that build ID, stages, lowercase paths, numbers,
   punctuation, heartbeat and bottom key instructions are legible and unclipped.
   No FTP client or five-minute wait is required for this font-only check.
4. B stops the service. Release B, press A, check that LOG CLOSED result 0 is
   readable, then START powers off. Confirm normal boot and remount the SD.

**Expected on-screen stage sequence and pass condition:** FTP CONFIG / ROOT →
AUTH / DEVICE ENTROPY → radio/scan → SDIO DATA CLOCK / SDIO 4-BIT → WPA2 → DHCP
BOUND → FTP SERVING. Correct default-font text throughout, responsive input and
clean log/START/normal boot. No photo needed unless rendering is wrong.

**Timeout/failure checkpoints and what to photograph or save:** Existing bounded
radio/authentication/DHCP/SD deadlines apply. If text overlaps, is clipped or has
missing glyphs, note the affected screen and save a photo without private network
addresses or credentials. On any runtime failure save the stage and sanitized
log; never post raw exception stack dumps, which may contain secrets.

**Safe exit, recovery, and rollback steps:** B → A/log close → START. Do not
remove mounted media or cut power during a write. Known-good four-bit rollback:
`python3 tools/prepare_sd.py --bundle dist/m4-debug-e18866eb2361 --sd-root /Volumes/Depth --reuse-config --keep-old`.
Select `firmftp-m4-debug-e18866eb2361` explicitly. Existing host bundles remain.

**Requested result fields:** M4-007, displayed build ID, cold/direct-Luma launch,
text legibility/alignment through FTP SERVING and LOG CLOSED, B responsiveness,
LOG CLOSED result, START and normal boot. One launch, no repeat FTP benchmark.
'''
