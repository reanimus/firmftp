# DEFAULT-STARTUP-firmftp-release-d58f3183edd5 — HARDWARE_PENDING

Prepared and packaged; not deployed. No tag or GitHub release has been created.

**Question:** Does a missing INI start with saved NAND networks and root/alpine,
keep FTP writes protected, and let Save settings create a persistent INI?

Source revision: `7af55b4efd4086e0b03e6d192692946c86033dc7` plus bundled source.patch.
Source patch SHA-256: `504b619efb670a884a96af45a8678c6c99977e3d6c488e2784a238ce83edfb25`.
Build-input SHA-256: `d58f3183edd5a795e5c0fa6339cf6aa97a14e5c4d6432847f31735e46c697f22`.
Release payload: `firmftp-release-d58f3183edd5.firm`.
FIRM bytes: 1391616.
FIRM SHA-256: `414e33283a9a4362245fdf8edce63d7657335473bd78925b1e647c18c83eeb42`.
Bundle: `dist/firmftp-release-d58f3183edd5`.
Status: HOST_TESTED / BUILD_VERIFIED; hardware pending.

## Changes and permitted writes

Only absent configuration selects defaults; an existing invalid/unreadable INI
still fails. Default service is firmftp.local:2121, root/alpine, whole SD,
protected writes, staged uploads, four sessions, INFO display and no file log.
Firmware SD overrides are preserved; without them firmware loads from NAND.
Saved system networks supply their credentials and paired IP settings.
First Save creates missing application directories and a checked, synchronized
INI. Existing settings are preserved on normal saves. Also includes the FTP
post-drain configuration-lifetime correction already covered by host tests.

Use an existing backed-up SD and existing chainloader; do not modify boot.firm,
NAND, firmware blobs, keys, AP settings or OS clock. Permitted writes: named
payload deployment, explicitly backed-up INI rename, first-save settings and
configured logs. No FTP upload or deletion test is required.

## Focused check

1. With the console safely off and SD mounted, deploy the verified bundle with
   `tools/prepare_sd.py --bundle dist/firmftp-release-d58f3183edd5 --sd-root <mounted-card> --reuse-config --keep-old`.
   Preserve the known-good `firmftp-release-475492ca3606.firm` payload.
2. Copy the existing `sd:/3ds/firmftp/firmftp.ini` to a private host backup.
   Rename the SD copy to `firmftp.ini.pre-default-test` only if that name is
   unused. Do not overwrite an earlier backup. Leave all other private files.
3. Eject normally. From full power-off, chainload the named FIRM through Luma.
   Confirm the default-settings INFO message, saved-network connection, FTP
   ready and protected writes. Connect with root/alpine and list the SD.
4. Change brightness in Settings and save. Expect Settings saved; use START to
   power off. Relaunch and confirm that the saved brightness persists and the
   missing-file message no longer appears. Credentials remain root/alpine unless
   explicitly changed in Settings. Note any error instead of retrying repeatedly.
5. START shutdown, confirm normal boot, then remount. Preserve the generated
   test INI privately, move it out of the runtime path, and restore the original
   INI from its exact backup name. Keep unrecognized files and recovery files.

Pass: absent-file startup, correct protected service/login, successful first
save and preference retained after reboot. Report model, build, sync/save error
if any, initial network source, login/protection, save/persistence and shutdown.
No private SSID/password or raw logs need be shared. If startup/save fails,
record the visible stage/result and use START if responsive. Restore the
original INI and known-good payload for rollback; never cut power during writes.

## Dependency and firmware identity

| Component | Pinned revision | Use / license |
| --- | --- | --- |
| open_agb_firm | `401c3dff900f658d3edf77ababcfaf5dca54a0a8` | startup/build/linker reference; unmodified base built first GPL-3.0-or-later |
| libn3ds | `ccbb6a94d60bea2e6a1901263251636b192bad3f` | Pinned submodule; selected build copy generated offline with patches/libn3ds-platform.patch. FatFs remains its pinned nested submodule. GPL-3.0-or-later; per-file notices retained |
| fatfs | `1cb54bc00235c93b33c76b0de4267bc10015562d` | Nested libn3ds dependency; existing wf-fatfs optimizations retained. Official R0.16 patch 2 and validation before cached cluster shifts are applied reproducibly through patches/fatfs-*.patch; see libraries/dependencies.json. FatFs permissive, see libraries/libn3ds/libraries/fatfs/LICENSE.txt |
| tf_psa_crypto | `1161f3fc92b07e4d9f88a80ea735891de20308a7` | PSA SHA-256 on both CPUs, SHA-1/AES on ARM11; per-CPU device-entropy-backed RNG (HMAC_DRBG on ARM9, CTR_DRBG on ARM11), fixed volatile key slots, no persistent storage or TLS. Apache-2.0 choice; upstream notices retained |
| lvgl | `80ca777e37a2b176770726a02e07a6fb79ef0b39` | Dual-screen software-rendered dashboard and log viewer; selected sources, no OS or GPU backend. MIT; bundled Montserrat/FontAwesome fonts retain their OFL notices |
| lwip | `a33328d0ee94ad4d4656dcf80cc60b83cba941e2` | Selected core/IPv4/Ethernet, mDNS, SNTP and headers; original hashes in libraries/lwip.upstream.json, local mDNS retained-question cleanup and IPv4 statistics patches, plus a checked SNTP validation/allocation patch. NO_SYS=1 raw API IPv4/UDP/DHCP/ARP/ACD/ICMP/TCP/IGMP mDNS/DNS-SD responder, DNS resolution and manual SNTP. IPv6, sockets, netconn and mDNS service search disabled. BSD-3-Clause; licenses/lwip.txt |
| wpa_supplicant | `4c3c58ba96d2f7984e236d0bb25a08d3464e4243` | Linked upstream RSN/WPA state machine, IE/key processing, PBKDF2/HMAC/PRF/AES wrap and selected utility code. Fixed-arena native OS/timer/RNG/crypto and NWM driver adapters. Exact original hashes and local header patch in libraries/wpa_supplicant.upstream.json and patches/wpa_supplicant-native-includes.patch. Native WPA2/CCMP, WPA1/TKIP, WPA1/AES, WPA2/TKIP and static WEP are exposed by explicit configuration. See docs/RELEASE.md for scoped hardware evidence; WPA3 is not exposed. BSD-3-Clause; licenses/wpa_supplicant.txt |
| godmode9_reference | `f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2` | Read-only NAND/AES/keydb and NCCH/TMD/LZSS reference; AES register sequence adapted in source/arm9/nwm_native.c, no GodMode9 filesystem/runtime imported. GPL-3.0; adapted AES sequence, licenses/godmode9.txt |

Runtime firmware comes from the console: NAND by default, explicit SD blobs override it. Reference fingerprint differences warn about compatibility; firmware and keys are not bundled.

Profile `ar6014-nwm-11264`: SDIO `0271:0201`, chip `0d000001`, BMI `2300006f` / type 2.

| File | Reference bytes | SHA-256 |
| --- | ---: | --- |
| database.bin | 488 | `58da8ad2fea337e962d372f63fba639ec4b2bc9c6d5d812e00fa920304d59e03` |
| main_type4.bin | 42475 | `99eefbd87d843bef410f954c97eb9d1ec15d60aa2baf680849b12a33bf33d70b` |
| stub_code.bin | 790 | `c9605f17190be86b6a7aa54cc474b05992b3a91f9ea9801d4e2cf54827fa17ea` |
| stub_data.bin | 56 | `3487dcfde4fc771a7a5daa2ad8a3ff345b66bf048eb4e661cfa82d070c6d2d5d` |
