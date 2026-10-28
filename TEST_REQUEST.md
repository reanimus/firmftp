# mDNS hardware check

Status: Initial resolution, service browse, target/port/TXT lookup and Transmit
connection/download by hostname are HARDWARE_PASS. Shutdown/normal-boot
observations remain unconfirmed. Deployed and readback-verified at
`/Volumes/Depth/luma/payloads/firmftp-debug-b208d118c124.firm`; existing configuration
and payloads were preserved. Effective hostname: `firmftp.local`, FTP port 2121.

## Question

Does the native radio/AP carry IPv4 mDNS queries and replies, so macOS can
resolve the configured `.local` name and find/connect to the advertised FTP port?

## Artifact and scope

- Build: `firmftp-debug-b208d118c124` (debug).
- Source: `21316d7ef3334b37b8ab71dfc8e7bdf37149aaca`, dirty tree.
- Build-input digest: `b208d118c124c46e1970e1f939bd9c28b2c5a5583d3aa2c78787df8142b6f572`.
- FIRM: `firmftp.firm`, 525312 bytes.
- SHA-256: `d26f1147653878e6f36125a27e2324574fb5ddb48ffb6ccd2de07357d06d32e5`.
- Bundle: `dist/firmftp-debug-b208d118c124.zip` and matching directory after packaging.
- Dependencies: pinned revisions in `dependencies.json`; lwIP
  `77dcd25a72509eb83f72b033d219b1d40cd8eb95` plus `patches/lwip-mdns.patch`.
  Wi-Fi firmware profile remains `ar6014-nwm-11264`, with the existing NAND/SD
  precedence and fingerprint warnings; see `config/firmware-profiles.json`.
- Changes: configurable mDNS hostname, `_ftp._tcp` discovery, responder lifecycle
  cleanup, and existing application buffers moved into the reserved FCRAM arena.
  The bundle also includes the previously prepared documentation/platform-format
  cleanup. FIRM sections, cache-line ownership and memory guards are unchanged.
- Console: the existing 3DS XL / Luma3DS 13.4. Existing working Wi-Fi credentials,
  TP-Link Omada EAP660 LAN and FTP configuration; no AP/security changes needed.

## Setup and permitted writes

Preserve private settings. Omitted `mdns_hostname` defaults to `firmftp`; optionally
set `mdns_hostname=bedroom-3ds` to test customization. Do not append a duplicate
key or include `.local` in the value. These settings do not require write unlock.
The existing FTP export root and any file logging remain as configured.

When deploying, use the explicit mounted SD destination and keep rollback:

```sh
python3 tools/prepare_sd.py --bundle dist/firmftp-debug-b208d118c124 --sd-root /Volumes/Depth --reuse-config --keep-old
```

The payload is under `sd:/luma/payloads/`, private configuration under
`sd:/3ds/firmftp/firmftp.ini`; existing user firmware/key paths remain unchanged.
Eject normally. Do not remove a mounted card or interrupt a write.

## Console and client steps

1. From full power-off, launch directly through Luma without visiting HOME Menu.
   Confirm build `firmftp-debug-b208d118c124` and wait for FTP ready. Within a few seconds,
   expect `FTP discoverable at firmftp.local:<configured port>` at INFO level.
   Substitute your custom label in this line and all commands below.
2. On the same LAN, run each macOS command separately; press Ctrl-C after observing
   the result (they continue watching rather than exiting):

   ```sh
   dns-sd -G v4 firmftp.local
   dns-sd -B _ftp._tcp local.
   dns-sd -L firmftp _ftp._tcp local.
   ```

   Resolve must show the console's current displayed IPv4 address. Browse/lookup
   must show `firmftp`, target `firmftp.local`, and the configured FTP port
   (normally 2121), with `path=/`. Allow about 10 seconds for each fresh query.
3. In Transmit, connect using ordinary FTP, hostname `firmftp.local`, the configured
   port and existing credentials. List a directory and download a disposable file.
   Compare it with its known source; do not enable writes just for this check.
4. Disconnect Transmit and press START for clean shutdown. Confirm normal boot
   still works. Save the resulting file log if enabled, or note any warning/stage.
   Normal mDNS cache expiry can leave an old browse entry after shutdown; the
   pinned responder does not emit goodbye records. Do not treat that as a live
   listener or as a failed cleanup test.

If the configured name conflicts, expect a warning while FTP still works by IP.
Choose a distinct label on SD and repeat the focused check after normal shutdown.
No AP outage is required. Reconnection after network/address change and malformed
DNS/cleanup behavior have host coverage; physical multicast recovery is not yet
claimed by this first console check.

## Failure and rollback

If discovery produces no result after 10 seconds, record whether FTP by the
numeric IP still works and whether the console showed a conflict/unavailable
warning. Do not keep retrying for minutes or change radio settings speculatively.
For a panic, photograph the build/stage/error. Exit normally using START when
available; preserve the known-good payload and choose it through Luma to roll back.
An older payload may reject the new setting: remove only `mdns_hostname` from the
private INI before using it. Do not replace `boot.firm`.

## Requested observations

Build ID; cold-launch procedure; configured label (no credentials); name resolution,
service lookup/port and Transmit result; any warning/error; safe shutdown and normal
boot result. Keep raw logs/reports under ignored `local/`, not in release docs.
