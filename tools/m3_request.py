"""Artifact-specific device entropy and plaintext SSID handoff."""
from build import FIRM_NAME


def request(m):
    v=m['validation']
    return f'''# M3-014 / Device entropy and plaintext SSID — HARDWARE_PENDING

**Question or hypothesis:** Can the existing ARM9 PRNG reads seed a fresh WPA2
SNonce, with plaintext SSID/passphrase configuration, through cold WPA2/DHCP and
three ping replies? One short launch; no ten-minute retest requested. M3-013
already covers the unavailable-AP check and supersedes unrun M3-010.

**Source revision / dirty-tree patch digest:** {m['source_revision']}; dirty={m['dirty']}.
source.patch SHA-256: `{m['source_patch_sha256']}`.
Build-input tree SHA-256: `{m['build_input_sha256']}`.

**FIRM filename / byte size / SHA-256:** `{FIRM_NAME}` / {v['bytes']} bytes /
`{v['sha256']}`.

**Build mode / embedded build ID:** {m['mode']} / `{m['build_id']}`.
Normal WPA2/IP diagnostic, no FTP or bad-key/absent-AP override.

**Dependencies / expected firmware profile and hashes:** open_agb_firm
401c3dff900f658d3edf77ababcfaf5dca54a0a8; libn3ds
ccbb6a94d60bea2e6a1901263251636b192bad3f; FatFs
1cb54bc00235c93b33c76b0de4267bc10015562d; TinyCrypt SHA-256
cf24c907a61c01bc2c4e1ee0ae24457c27a840a2; MbedTLS 3.6.5 SHA-1/AES-128/CTR_DRBG from
Android3DS 3227b806deb5bd1a3ba1a03fb4fc94a5bab23162, Apache-2.0 choice;
lwIP 2.2.1 commit77dcd25a72509eb83f72b033d219b1d40cd8eb95, BSD-3-Clause,
NO_SYS=1 raw API, IPv4/UDP/DHCP/ARP/ACD/ICMP/TCP. Calico/Linux/hostap are pinned
protocol references, not linked runtimes. Imported-file hashes, notices,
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

**Changed since last known-good build:** Literal UTF-8 `ssid=` configuration;
`wifi_auth=passphrase` requires only m3-psk.txt. All native credential modes use
64 alternating ARM9 reads of 0x10011000/0x10011010, SHA-256 conditioning and
MbedTLS AES-128 CTR_DRBG. No seed-register/OTP access or register writes. Gross
stuck-source detection and bounded failures; no host nonce fallback or marker
writes. Existing auth-file mode remains compatible. No exception-stack or
cryptographic-library patches. Host simulation does not validate native entropy.

**Console and launch method needed:** Existing 3DS XL / Luma3DS 13.4. Fully
power off, launch directly through Luma without HOME Menu. No battery removal.

**AP/security/channel settings needed:** Existing Omada EAP660 WPA2/WPA3 network,
WPA2-PSK/CCMP, optional PMF, 2.4 GHz (previous channels 1/11); AP available.

**Exact SD files and destinations (no secrets in the example):**

- `{FIRM_NAME}` → `sd:/luma/payloads/firmftp-{m['build_id']}.firm`
- Existing four runtime firmware files, m0-test.bin and `sd:/ftp/`
- `sd:/3ds/firmftp/m3.ini`: restore the actual network locally, replace the
  `scan_ssid_hex=` line with `ssid=Your actual network name`, add
  `wifi_auth=passphrase`, and retain schema/export/profile/log settings.
- Existing `sd:/3ds/firmftp/m3-psk.txt`: correct private passphrase.
- Saved log: `sd:/3ds/firmftp/m3-{m['build_input_sha256'][:12]}-<n>.log`.

**Preconditions and permitted writes:** Backed-up/spare card. Preserve a local
private copy of the old configuration for rollback. Literal SSID is 1–32 UTF-8
bytes with no quoting/escapes/inline comments; spaces matter. Specify only one
SSID form. Auth files/old nonce markers remain untouched and are ignored in
passphrase mode. The payload reads credentials and writes only the explicitly
A-requested sanitized log when allow_log_write=1. No NAND/bootloader/calibration
writes. Stack/register crash dumps remain sensitive.

**Numbered launch and client-test steps:**

1. Install the bundle, then edit the private configuration as above using a local
   text editor. The previous test intentionally selected a nonexistent network;
   restore your actual SSID. Do not paste credentials into chat or shell history.

   ```sh
   python3 tools/prepare_sd.py --bundle dist/{m['build_id']} --sd-root /Volumes/Depth --reuse-config
   ```

   If m3-psk.txt already contains the correct passphrase, no credential setup is
   needed. Otherwise, after selecting wifi_auth=passphrase, use the hidden prompt:

   ```sh
   python3 tools/setup_auth.py --sd-root /Volumes/Depth
   ```

   No --renew. A differing existing password file must be edited locally; it is
   never overwritten by the helper.
2. Eject normally, insert into the powered-off console, cold-launch
   `firmftp-{m['build_id']}` and verify its build ID. Expect AUTH / DEVICE ENTROPY,
   then SDIO/BMI/HTC/WMI/scan, association, WPA2 MIC VERIFIED, KEY INSTALL,
   DHCP BOUND and TCP CLIENT WAIT.
3. During the 120-second client-wait window, run on the Mac:

   ```sh
   python3 -c 'import ipaddress, subprocess; host=str(ipaddress.IPv4Address(input("Console IPv4 (local only): "))); subprocess.run(["ping", "-c", "3", host], check=True)'
   ```

   Require three replies; keep the address out of the report. Press B to end
   the diagnostic, release B, then A to save. Expect LOG CLOSED result 0.
4. Use START for safe shutdown, confirm normal boot, power off and remount the
   card. Report completion and ping result. No nonce-renewal step is needed.

**Expected on-screen stage sequence and pass condition:** Sequence above;
`plaintext_config=1`, `passphrase_derived=1`, `device_nonce=1`, `entropy_error=0`,
`entropy_words=64`, `nonce_reserved=0`, `nonce_slot=255`, credential/auth errors0,
WPA2/DHCP and ICMP RX/TX, followed by intentional B cancellation with clean SD,
radio and IP resources. No raw random values, keys or SSID are logged. One
successful boot validates this path, not an entropy-rate or cross-boot statistical claim.

**Timeout/failure checkpoints and what to photograph or save:** PBKDF2 30s;
entropy outer deadline 2s, each IPC response independently bounded at 5s with
terminal FAIL STOP on peer failure (total can exceed outer deadline by one call).
Repeated same word on either PRNG lane stops at DEVICE_ENTROPY/STUCK. No retries
or fallback. Normal scan12s/total45s, association6s, handshake6s, DHCP20s.
Save ordinary sanitized failures with A after safe stop. On an early fatal stop,
record only build/stage/public error, not raw secret-bearing registers/stack.

**Safe exit, recovery, and rollback steps:** Normal B → A/log close → START.
Do not remove mounted media or interrupt writes. Fatal exception UI attempts
bounded ARM9 cleanup and fresh A/B/X/Y power-off; IPC FAIL STOP is a separate
terminal path. For rollback restore the private old config (hex SSID, no
wifi_auth key) and use `dist/m3-debug-aff8eca7bebf` with --reuse-config --keep-old.
That old payload still needs its valid auth file and unused host nonce markers;
use its archived helper/request if renewal is necessary. Known-good host bundles
are retained, even when recognized older SD payloads are pruned.

**Requested result fields:** M3-014, displayed build, cold/direct-Luma procedure,
TCP CLIENT WAIT, three ping replies, saved sanitized log, both SD checks,
LOG CLOSED0, START shutdown and normal boot. Existing console/AP facts need not
be repeated. No private SSID/password/PMK/nonces, addresses or raw crash dumps.
'''
