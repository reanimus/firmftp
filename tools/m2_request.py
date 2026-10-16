"""Render the current, artifact-specific M2 operator handoff."""
from build import FIRM_NAME

def request(m):
    v=m['validation']
    return f'''# M2-005 / M2 — HARDWARE_PENDING

**Question or hypothesis:** Does accepting the observed single surplus word in
the channel reply allow the declared channels to validate and scanning to begin?
M2-004 identified LENGTH: count 13, body 30 bytes, required 28. Reference receivers
use only the declared count. This revision allows compact replies or one extra
word, validates every declared frequency, and never scans the extra word as a
channel. The surplus word's meaning and contents are unknown. Run one cold launch;
no successful scan or five-launch gate is assumed.

**Source revision / dirty-tree patch digest:** {m['source_revision']}; dirty={m['dirty']}.
Included source.patch SHA-256: `{m['source_patch_sha256']}`.
Build-input tree SHA-256: `{m['build_input_sha256']}`.

**FIRM filename / byte size / SHA-256:** `{FIRM_NAME}` / {v['bytes']} bytes /
`{v['sha256']}`.

**Build mode / embedded build ID:** {m['mode']} / `{m['build_id']}`.

**Dependencies / expected firmware profile and hashes:** open_agb_firm
401c3dff900f658d3edf77ababcfaf5dca54a0a8 / libn3ds
ccbb6a94d60bea2e6a1901263251636b192bad3f / FatFs
1cb54bc00235c93b33c76b0de4267bc10015562d. TinyCrypt SHA-256
cf24c907a61c01bc2c4e1ee0ae24457c27a840a2. Full tool/source identities and licenses
are in manifest.json, dependencies.json, and docs/M2-RADIO.md.

Runtime profile **ar6014-nwm-11264** requires SDIO 0271:0201, chip 0d000001,
BMI 2300006f / type 2. All three identities and all four firmware hashes were
observed again in M2-004. Reuse the existing verified files under
`sd:/3ds/firmftp/firmware/ar6014-nwm-11264/`:

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| database.bin | 488 | 58da8ad2fea337e962d372f63fba639ec4b2bc9c6d5d812e00fa920304d59e03 |
| main_type4.bin | 42475 | 99eefbd87d843bef410f954c97eb9d1ec15d60aa2baf680849b12a33bf33d70b |
| stub_code.bin | 790 | c9605f17190be86b6a7aa54cc474b05992b3a91f9ea9801d4e2cf54827fa17ea |
| stub_data.bin | 56 | 3487dcfde4fc771a7a5daa2ad8a3ff345b66bf048eb4e661cfa82d070c6d2d5d |

The bundle contains no firmware. No extraction repeat is needed on the tested
card. For a replacement card only, follow **docs/FIRMWARE.md**; its checks must
pass before a radio test. Never upload the module or blobs to chat.

**Changed since last tested build:** M2 `m2-debug-ec5bcc0f9159`
(FIRM SHA-256 `539f267197fb866bd966c7c77b2240e74735d7569ac688ddcc4bf3a28055fb9d`)
identified the exact-length rejection. The new bounded length rule accepts zero
or two surplus bytes, then validates/commits only the declared channel entries.
Missing entries, odd/excess trailing lengths, invalid frequencies and duplicates
still stop. Synthetic regression fields reproduce the count/length failure; the
frequencies and surplus word are synthetic because those bytes were not logged.
Accepted channel frequencies and bounded WMI command-error ID/status fields now
appear in logs, without raw packets or private network identities. Bootstrap,
clocks, SDIO, passive scan commands and deadlines are unchanged. Setup reuses the
private config and removes recognized older payloads after readback. Prior host
bundles remain archived.

**Console and launch method needed:** Your **3DS XL / Luma3DS 13.4 chainloader**.
Full power-off, then launch directly through Luma without HOME Menu or a
compatibility mode. Other MCU models stop before radio writes. Battery removal
is unnecessary. Keep the known-good M0/M1 host bundles and normal boot intact.

**AP/security/channel settings needed:** Keep the existing AP and private SD
configuration, including WPA2 security. No AP change or password is needed for
the passive scan. Logs contain no network names or MACs.

**Exact SD files and destinations:**

- `{FIRM_NAME}` → `sd:/luma/payloads/firmftp-{m['build_id']}.firm`
- Reuse `sd:/3ds/firmftp/m2.ini` (existing private SSID and log opt-in).
- `sd/3ds/firmftp/m0-test.bin` → `sd:/3ds/firmftp/m0-test.bin` (unchanged 513-byte fixture)
- Four separately verified firmware files → profile directory listed above.
- Keep the existing `sd:/ftp/` directory; nothing is exported in M2.

**Preconditions and permitted writes:** Use a backed-up or spare SD. The helper
copies only named files and refuses symlinks/different existing files. Once all
copied files pass readback, it removes only exact filename/size/SHA matches in
`payload-history.json`, including earlier milestones and rollback entries. This
includes the superseded M2 builds through ec5bcc0f9159 and earlier M0/M1 payloads
if present. The current payload, unknown/modified files, boot.firm,
configuration, firmware and logs are untouched. Host bundles remain available
for rollback. `--keep-old` disables this cleanup.
The existing log opt-in permits one new log only after a
local A press and passing before/after SD checks. Each log is at most 12288 bytes,
named `sd:/3ds/firmftp/m2-<source-id>-<0..9>.log`, never replaced or deleted.
The payload uses only volatile radio RAM and reviewed operational registers.
The Nintendo helper reads genuine radio EEPROM calibration; no host-created
board data, EEPROM programming, NAND access, bootloader edit or persistent
radio setting is used. Scan commands request passive listening, not association.

**Numbered launch and client-test steps:**

1. Reuse the tested card and firmware. With the powered-off console's card
   mounted on the Mac, copy this build's distinct payload. If it has already been
   deployed, skip the copy. Otherwise, from the unpacked bundle directory run:

   ```sh
   python3 prepare_sd.py --sd-root /Volumes/Depth --reuse-config
   ```

   This preserves the tested configuration without asking for the SSID again.
   For a new card only, use `--enable-logs --prompt-ssid` instead of `--reuse-config`.
   `python3 prepare_sd.py --help` and `python3 firmware.py --help` explain the
   helpers. Report any refusal instead of overwriting a differing config.
2. Eject normally in Finder, insert into the fully powered-off console, hold
   START during power-on, and select `firmftp-{m['build_id']}` in Luma.
   Do not visit HOME Menu first. Check the displayed build ID and model.
3. Allow up to **60 seconds**. Look for progress past **CHANNEL QUERY** into
   **PASSIVE SCAN**. The desired full result is **M2 READY**, **HTC: 1 WMI: 1**,
   **Target: at least 1**, **FW checked: 4/4**, both SD checks **PASS**, and
   **Reset held: 1**. Any SAFE STOP is useful; save the named stage/error and
   CH check if present. This change does not promise scan success.
   Heartbeat/buttons should remain responsive.
4. On success or a responsive M2 SAFE STOP, press A once. Wait for **LOG CLOSED**,
   result **0**. Press START to unmount/power off. Confirm normal boot still works.
5. Run **one cold launch only** and return its log before repeating. M2's eventual
   five-consecutive-launch gate is pending; this request does not claim it passed.
   With the console off, mount the card again and tell me it is ready, or return
   the new sanitized `m2-<source-id>-<n>.log`. No FTP/client action is needed.

**Expected on-screen stage sequence and pass condition:** DISPLAY → SD checks
→ FW SD LOAD → M1 identification → FW VALIDATE → COLD STATE → BMI TARGET INFO
→ RADIO CLOCKS → HELPER LOAD/EXECUTE → MAIN FW LOAD → DATASET LOAD → BMI HANDOFF
→ BOARD READY → HTC READY WAIT/CONNECT/SETUP → WMI READY WAIT → CHANNEL QUERY
→ PASSIVE SCAN → SCAN COMPLETE → SD FIXTURE AFTER → M2 READY. The first question
is whether channel validation accepts the declared list. Save a matching log
whether the scan succeeds or a later failure appears. Channel diagnostics retain
count/actual/required sizes, the rejection rule and offending entry when present.
Accepted `channel_index/mhz` values and `wmi_command_error_valid/command/code`
help identify later failures. Validity flags distinguish observed fields from
missing fields, not acceptance. One successful scan would still leave repetitions pending.

**Timeout/failure checkpoints and what to photograph or save:** BMI credits and
ordinary replies have 1 s deadlines; helper reply 5 s; board, HTC and WMI readiness
3 s; channel reply 2 s; scan 12 s; complete M2 session 45 s. Underlying commands
retain 250 ms deadlines and the extended M1 session is capped at 60 s. B cancels;
START cancels then exits. No automatic retry. Distinct failures include FW_SIZE,
FW_HASH, FW_FORMAT, UNSUPPORTED, NOT_COLD, BMI_*_TIMEOUT, BOARD_*, HTC_*, WMI_*,
NO_NETWORKS, SCAN_TIMEOUT, SCAN_FAILED, AP_NOT_FOUND, and AP_UNCONFIGURED.
Record the last M2 stage, named error, CH check (or HTC check) and sanitized log. Firmware
SD failures show a filesystem code and file index 0=database, 1=main, 2=code,
3=data; 255 means all files loaded. If the screen freezes or logging fails,
photograph only the build/stage/error. SSIDs/MACs/passwords are never displayed.

**Safe exit, recovery, and rollback steps:** M1's cleanup asserts radio reset and
disables its dedicated clock after success, failure or cancellation, then SD is
rechecked. START follows the passing unmount/power-off path. Do not interrupt a
log write/sync or remove a mounted card. On a read-only terminal FAIL STOP,
capture the screen and use normal held-POWER shutdown. If a log write stalls,
leave power on and report before recovery. Normal boot remains available. For
M1/M0 rollback, copy its FIRM from the archived host bundle back to its original
distinct filename under `luma/payloads/`. RAM logs do not
survive reboot. No extra cold launches are requested until this result is reviewed.

**Requested result fields:** Use result-template.txt or send the one new log plus
launch procedure, visible M2 result/CH check, LOG CLOSED result, START
shutdown and normal boot. Known console/loader need only be repeated if changed.
Never include a password or private SSID/config/module. Firmware hashes, stage
times and transfer counts are logged. A saved log is sufficient; a photo is
needed only if logging fails. Physical-console evidence is HARDWARE_PENDING;
host simulations and successful builds are not hardware passes.
'''
