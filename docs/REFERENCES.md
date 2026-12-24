# Source provenance and licenses

Exact locks and reuse notes are in [dependencies.json](../dependencies.json).
Pinned submodules and `*.upstream.json` inventories preserve upstream revisions
and original selected-file hashes. See [dependency preparation](DEPENDENCIES.md). Local libn3ds
changes are defined by [the current recipe](../libraries/dependencies.json)
and reproduced by the checked-in [patches](../patches/); builds compile the
prepared, hash-verified copies without modifying the submodules. Upstream notices and [licenses](../licenses/) are retained.
The owned ARM9 dispatcher in `source/arm9/ipc_dispatch.c` is adapted from the
pinned libn3ds `source/arm9/ipc_handler.c` and retains its original notice. The
platform patch leaves a forwarding entry point in that donor file.

| Component/reference | Pinned revision | License |
| --- | --- | --- |
| open_agb_firm | [401c3dff900f](https://github.com/profi200/open_agb_firm/tree/401c3dff900f658d3edf77ababcfaf5dca54a0a8) | GPL-3.0-or-later |
| libn3ds | [ccbb6a94d60b](https://github.com/profi200/libn3ds/tree/ccbb6a94d60bea2e6a1901263251636b192bad3f) | GPL-3.0-or-later; per-file notices retained |
| fatfs | [1cb54bc00235](https://github.com/WonderfulToolchain/wf-fatfs/tree/1cb54bc00235c93b33c76b0de4267bc10015562d) | FatFs permissive, see libraries/libn3ds/libraries/fatfs/LICENSE.txt |
| inih | [26254ee9de76](https://github.com/benhoyt/inih/tree/26254ee9de7681f8825433415443e7116ff24b98) | BSD-3-Clause |
| lodepng | [344b4b442d0d](https://github.com/lvandeve/lodepng/tree/344b4b442d0de0787a999724dd6569461a00c92c) | Zlib |
| ctr_firm_builder | [3dd773dfe331](https://github.com/derrekr/ctr_firm_builder/tree/3dd773dfe331962d073876b26ddcd38b3e79294e) | GPL-3.0-or-later; bundled PolarSSL notices |
| dma330as | [61a8748b67ea](https://github.com/profi200/dma330as/tree/61a8748b67eabc74b76af93af9bb3fcf83d5667e) | GPL-3.0-or-later |
| calico_reference | [81b75e314d57](https://github.com/devkitPro/calico/tree/81b75e314d57ed1784545e28554e567f26f572f1) | ZPL-2.1; licenses/calico.txt |
| android3ds_reference | [3227b806deb5](https://github.com/Octoblimp/Android-Eclair-3DS/tree/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162) | Repository Apache-2.0; referenced Linux portions GPL-2.0; no Linux source imported |
| linux_cis_reference | [7071ec29fd3e](https://github.com/torvalds/linux/tree/7071ec29fd3ebd55d00a70cb6482e98d4702c5f2) | GPL-2.0-or-later; no code copied or linked |
| tf_psa_crypto | [1161f3fc92b0](https://github.com/Mbed-TLS/TF-PSA-Crypto/tree/1161f3fc92b07e4d9f88a80ea735891de20308a7) (1.3.0) | Apache-2.0 choice; licenses/tf-psa-crypto.txt; original notices retained |
| Mbed TLS | [eafb4a72592a](https://github.com/Mbed-TLS/mbedtls/tree/eafb4a72592addfd5ba1326caad2f3e9adef49ad) (4.3.0) | Apache-2.0 choice; upstream LICENSE and notices retained |
| Updater public roots | [Certifi bf6a4859116b](https://github.com/certifi/python-certifi/tree/bf6a4859116b0cba96673893e394298bbe529b1f) | Mozilla CA data, MPL-2.0; licenses/update-ca.txt |
| hostap_reference | [d945ddd36808](https://git.w1.fi/cgit/hostap) | BSD-3-Clause reference; no source copied or linked |
| godmode9_reference | [f3b9ec7a50b8](https://github.com/d0k3/GodMode9/tree/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2) | GPL-3.0; adapted AES register sequence, licenses/godmode9.txt |
| lwip | [a33328d0ee94](https://github.com/lwip-tcpip/lwip/tree/a33328d0ee94ad4d4656dcf80cc60b83cba941e2) | BSD-3-Clause; licenses/lwip.txt |
| ftpd_reference | [ac23689a0e65](https://github.com/mtheall/ftpd/tree/ac23689a0e65a7b8b7015fbeda380be36070a4f9) | GPL-3.0; reference only, no source copied or linked |
| LVGL | [v9.6.0 / 80ca777e37a2](https://github.com/lvgl/lvgl/tree/80ca777e37a2b176770726a02e07a6fb79ef0b39) | MIT; bundled Montserrat/FontAwesome fonts retain OFL notices in licenses/ |
| wpa_supplicant | [4c3c58ba96d2](https://git.w1.fi/hostap.git) | BSD-3-Clause; licenses/wpa_supplicant.txt |

## Linked and adapted components

The log viewer's color themes other than System use color values from
[Solarized](https://github.com/altercation/solarized) (README),
[Gruvbox](https://github.com/morhetz/gruvbox) (`colors/gruvbox.vim`),
[Dracula](https://github.com/dracula/dracula-theme) (README, open-source
palette), [Nord](https://github.com/nordtheme/nord) (`src/nord.css`),
[Catppuccin](https://github.com/catppuccin/palette) (`palette.json` 1.8.0,
Mocha flavor), [Tokyo Night](https://github.com/tokyo-night/tokyo-night-vscode-theme)
(README and `themes/tokyo-night-color-theme.json`, Night variant),
[One Dark](https://github.com/atom/one-dark-syntax) (`styles/colors.less`,
whose HSL values are converted to RGB here) and
[Rosé Pine](https://github.com/rose-pine/palette) (`dist/css/rose-pine.css`,
main variant), as published on 2026-12-24. All eight are MIT-licensed; their
notices are in [licenses/log-themes.txt](../licenses/log-themes.txt). Only the
hex values in `source/ui/app_ui_log.c` come from them. Which palette color
serves which role, for example which one marks debug entries, is this
project's choice.

Project-owned code is licensed under GPL-3.0-only; see [LICENSE.txt](../LICENSE.txt).
Third-party components retain their original license grants, including any
"or later" permissions. The GodMode9-derived NAND adapter is GPL-3.0-only,
so the combined program is not offered under future GPL versions.

Native startup, storage and display derive
from open_agb_firm/libn3ds; FatFs remains the pinned nested source. Its existing
origin-directory stat configuration is enabled for sdmc:/ metadata. Local changes
add bounded hardware/IPC waits, asynchronous owner handling, panic cleanup,
allocator reservation and console newline handling. File management enables the
pinned FatFs sharing locks (68 slots), adds ARM9 ancestor checks and serialized
replacement/typed-removal IPC. FatFs f_rename/f_unlink check exact-object sharing;
ancestor/self-descendant constraints are enforced by our wrapper. The actual
FatFs RAM-disk tests cover aliases, locks, replacement and rollback.
The derived filesystem implementations are maintained in
`source/arm9/filesystem.c` and `source/arm11/filesystem_ipc.c`; both retain their
original libn3ds/open_agb_firm copyright and license notices. Their donor
translation units are emptied by the platform patch to prevent duplicate owners.

The Linux 6x10 bitmap font is retained as supplied by pinned libn3ds, without a
replacement or BDF conversion. Its header credits Linux;
Linux's [`lib/fonts/font_6x10.c`](https://github.com/torvalds/linux/blob/master/lib/fonts/font_6x10.c)
carries a GPL-2.0 identifier. The project's decision to retain the glyph data
rests on the US copyright distinction between typeface designs and software
that generates them; see [Copyright Office Compendium §906.4](https://www.copyright.gov/comp3/chap900/ch900-visual-art.pdf).
This is the project's US-law rationale, not a relicensing of upstream code or a
claim about other jurisdictions. Preserve the existing source attribution.

Pinned lwIP supplies the raw IPv4 stack and its BSD-3-Clause
[mDNS responder](https://github.com/lwip-tcpip/lwip/tree/a33328d0ee94ad4d4656dcf80cc60b83cba941e2/src/apps/mdns).
The selected app sources and headers remain at that revision; the local
`patches/lwip-mdns.patch` releases retained truncated-query chains and their
timeouts before freeing a removed interface. Response/rate-limit timer cleanup
is supplied by the pinned upstream version. The ftpd mDNS implementation was
reviewed as a behavior reference; none of its responder code was copied. Pinned wpa_supplicant supplies the actual
WPA/RSN state machine and reviewed cryptographic processing; bounded native glue
adapts timers, heap, RNG and NWM keys. TF-PSA-Crypto supplies selected AES/SHA/RNG
primitives, including SHA-256 for firmware and SAVE integrity. See
[the supplicant port](WPA-SUPPLICANT.md) for linked files and excluded modes.
LVGL supplies both screens' software renderer and widgets; its Montserrat
fonts include upstream FontAwesome symbols. Their MIT/OFL notices are retained
in the source selection and release bundles. The top log viewer uses an LVGL adapter for the donor
bitmap font described above, without copying or modifying the font data. See [the interface port](INTERFACE.md).
The compiler/newlib/libgcc are external toolchain components with their own notices.

The NAND loader adapts GodMode9’s AES register sequence under GPL-3.0 and uses
its NAND/keydb/NCCH/TMD formats as references; see [firmware](FIRMWARE.md).
Calico, Android-Eclair-3DS/Linux and ftpd are implementation/format
references, not imported OS/runtime stacks. Their per-source licenses and exact
reuse distinctions remain in the manifest and detailed source reviews. Nintendo
firmware is never distributed, embedded into the build or replaced with fabricated
calibration. [Firmware preparation](FIRMWARE.md) records local extraction provenance.

## Source facts and evidence boundaries

- [SDIO](SDIO.md) records controller ownership, register widths, CIS parsing,
  PIO and bounded timeout rationale against pinned donors.
- [Bootstrap](RADIO.md) records the supported chip/firmware profile, addresses,
  helper sequence, calibration, HTC/WMI and firmware digest provenance.
- [Network](NETWORK.md) records frame/key/entropy/IP integration.
- [Architecture](ARCHITECTURE.md) describes current ownership and memory. Existing
  libn3ds `source/arm11/start.s` (`mapDspRam`),
  `source/arm11/drivers/mmu.c` and `include/mem_map.h` supply the DSP bank mapping,
  page protections, 508 KiB usable range and guard/vector reservations. The pinned
  `ctr_firm_builder` accepts up to four sections; this build uses all four. The pinned
  devkitARM newlib `_sbrk_r` honors explicit `fake_heap_start`/`fake_heap_end` bounds;
  startup supplies the reserved FCRAM heap before constructors.
- The actual pinned FatFs host RAM-disk test proves stat-origin behavior and the
  difference between SFN stat and enumerated long names; it does not prove hardware.
- Entropy uses the existing ARM9 PRNG register reader, conditioned through [the PSA backend](CRYPTO.md). Its hardware entropy quality has not been measured. No clock-only seed,
  OTP/fuse programming or network-accessible NAND path is introduced.

### New 3DS clock and cache

The pinned [libn3ds power driver](https://github.com/profi200/libn3ds/blob/ccbb6a94d60bea2e6a1901263251636b192bad3f/source/arm11/drivers/pdn.c)
supplies the power sequence, interrupt routing, settling delay and GPU flags.
[CFG11_SOCINFO](https://www.3dbrew.org/wiki/CONFIG11_Registers#CFG11_SOCINFO)
identifies retail LGR2. [PDN_LGR_SOCMODE](https://www.3dbrew.org/wiki/PDN#PDN_LGR_SOCMODE)
describes the WFI requirement and mode 5. The [physical map](https://www.3dbrew.org/wiki/Memory_layout#0x17E10000)
identifies the extra FCRAM and L2C-310 page. The
[Arm PL310 technical reference](https://documentation-service.arm.com/static/5e8e1bc3fd977155116a451c)
defines ID, associativity, control, cache sync and way maintenance registers.
[Arm erratum 588369](https://documentation-service.arm.com/static/5fa3e384b1a7c5445f2916cf#page=16)
affects r0p0 and r1p0 and was fixed in r2p0. The documented New 3DS
controller is r3p3. Startup and live changes use separate clean and invalidate commands.
[KernelSetState type 10](https://www.3dbrew.org/wiki/SVC#KernelSetState)
documents independent clock and L2 controls. The pinned libn3ds
`pdn.h`, `timer.c`, `interrupt.c` and `system.c` specify the two LGR2
frequencies, the banked sleep timer, interrupt routing and core 1 standby.

## Client metadata, UTF-8 and clock

Protocol behavior follows [RFC 3659](https://www.rfc-editor.org/rfc/rfc3659.html)
(REST STREAM, MLST/MLSD/OPTS and UTC MDTM/Modify) and
[RFC 2640](https://www.rfc-editor.org/rfc/rfc2640.html) (UTF-8 path encoding).
Native FatFs already has FF_LFN_UNICODE=2; the existing byte limits remain bounded.
Calendar arithmetic and the bounded TZif reader are project code. IANA tzdb
code/data are fetched using `config/tzdb.json`; upstream zic runs on the build
host and zoneinfo files ship on SD. Their LICENSE is included in bundles; see
[timezone data](TIMEZONES.md).

Pinned libn3ds `MCU_getRtcTimeDate` supplies seven raw RTC bytes;
[open_agb_firm's RTC filename formatting](https://github.com/profi200/open_agb_firm/blob/401c3dff900f658d3edf77ababcfaf5dca54a0a8/source/arm11/oaf_video.c#L327)
was inspected locally at the pinned donor revision in dependencies.json and uses
BCD fields/year 2000. The Nintendo OS adjustment is separate (operator-supplied
platform correction); it is not read. Treating the raw RTC as UTC is an explicit
NTP synchronization convention, not a claim about its factory or current contents.

## Timestamp updates and direct upload recovery

MFMT follows the syntax, UTC interpretation and `213 Modify=...; path` reply in
[draft-somers-ftp-mfxx-04](https://datatracker.ietf.org/doc/html/draft-somers-ftp-mfxx-04).
This is an expired Internet-Draft, not an RFC. FAT stores two-second local times.
Pinned FatFs `f_utime` syncs metadata but does not call its sharing-lock checker;
our serialized wrapper enforces file and ancestor locks before it.

[ProFTPD mod_xfer](http://www.proftpd.org/docs/modules/mod_xfer.html) documents
HiddenStores as an optional two-step upload mode incompatible with REST uploads.
[vsftpd configuration](https://security.appspot.com/vsftpd/vsftpd_conf.html)
defaults `delete_failed_uploads` to NO. These support the conventional alternative:
retain partial contents under the requested filename and let SIZE/REST/STOR resume.
firmftp exposes it explicitly as `upload_mode=direct`; it adds no recovery journal.

## ASCII representation

[RFC 959 §3.1.1.1](https://www.rfc-editor.org/rfc/rfc959.html#section-3.1.1.1)
defines NVT-ASCII transfer representation; [RFC 854](https://www.rfc-editor.org/rfc/rfc854.html)
defines CRLF as newline and CR-NUL as literal CR. The LF local representation,
permissive preservation of malformed bare CR/LF and pass-through of other bytes
are documented implementation choices. This is streaming conversion of file data,
separate from control-channel Telnet framing and pathname encoding.
[RFC 3659 §4.2](https://www.rfc-editor.org/rfc/rfc3659.html#section-4.2)
allows SIZE refusal when conversion/counting overhead is excessive; §5 explains
why ASCII restart offsets require conversion-aware mapping. This implementation
returns 550 for ASCII SIZE and 504 for ASCII REST instead of using local offsets.
No additional imported source or dependency was needed.

### Saved system-network configuration

The read-only loader extends the existing pinned GM9 NAND foundation. New
`source/system_save.c` implements bounded DISA/DPFS/IVFC/SAVE parsing, referencing
GM9 `disadiff.c`, `saveexsv.c` and `ifat_common.h` at
`f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2`. `saved_networks.c` decodes CFG Wi-Fi
blocks using 3dbrew Config Savegame revision 23867 and the documented AC security
enum. No OS services, new dependency, write API or private input was imported.
Detailed pinned links and uncertainties are in [SYSTEM-NETWORKS](SYSTEM-NETWORKS.md).

### LCD brightness calibration

- Pinned libn3ds `ccbb6a94d60bea2e6a1901263251636b192bad3f`,
  `include/arm11/drivers/hw_cal.h` and `source/arm11/drivers/hw_cal.c`:
  HWCAL/BacklightPwmCal layout, aging flag and reverse CRC16 (seed 0x55AA).
  `source/arm11/drivers/lcd.c` provides the reused luminance-to-PWM conversion.
  The same pin's `hid.c` maps inverted external hardware status bit 1 to shell
  closed. `mcu.c` and `mcu_regmap.h` define shared interrupt handling and the
  lid event masks. `gfx.c` and `lcd.c` provide the backlight power sequence
  and single-panel handling on Original 2DS.
- [3dbrew Flash Filesystem](https://www.3dbrew.org/wiki/Flash_Filesystem):
  fixed CTRNAND `ro/sys/HWCAL0.dat` and `HWCAL1.dat` locations.
- [open_agb_firm configuration reference](https://github.com/profi200/open_agb_firm/blob/401c3dff900f658d3edf77ababcfaf5dca54a0a8/README.md):
  luminance units, default 64, Old/New model bounds and recommendation of ≤64.
- [GBATEK CCAL format](https://problemkaputt.de/gbatek-3ds-files-ccal-format-hardware-calibration-hwcal.htm):
  factory revision ordering, fixed file size, data bounds and PWM record layout.

- Embedded timezone loading uses Luma3DS 13.4 at
  [`b3282131c4c0`](https://github.com/LumaTeam/Luma3DS/tree/b3282131c4c091cfa9a57d59c1b6fc67f08a3a3f):
  [`checkFirm`](https://github.com/LumaTeam/Luma3DS/blob/b3282131c4c091cfa9a57d59c1b6fc67f08a3a3f/arm9/source/firm.c#L60)
  accepts baseline FCRAM destinations and rejects overlap with its image staged
  at 0x20001000;
  [`doLaunchFirm`](https://github.com/LumaTeam/Luma3DS/blob/b3282131c4c091cfa9a57d59c1b6fc67f08a3a3f/arm9/source/chainloader.c#L56)
  copies all four sections before handing off. The database region ends below
  Luma's upper-FCRAM chainloader area. No Luma code is incorporated.

## Updater boot and transport references

The bounded ARM9 argument capture follows Luma3DS 13.4
[`chainloader.c`](https://github.com/LumaTeam/Luma3DS/blob/b3282131c4c091cfa9a57d59c1b6fc67f08a3a3f/arm9/source/chainloader.c)
and the boot9strap-style `argc`, `argv`, `0xBEEF` handoff. It copies argv[0]
before donor TCM/runtime setup; a missing SD path disables installation.
The selected Mbed TLS client and X.509 parser provide TLS/certificate processing;
project code supplies bounded raw-lwIP I/O and the HTTP/manifest parsers.
`patches/mbedtls-tls13-key-update.patch` is project-written from
[RFC 8446](https://www.rfc-editor.org/rfc/rfc8446) sections 4.6.3, 5.1 and 7.2
on top of the library's own functions, and carries the library's license choice.
CA input hashes, selected subjects and generation provenance are recorded in
`config/update-ca.json`. See [updates](UPDATES.md) for trust and validation limits.

The map picker uses GNOME Control Center's
[timezone search](https://github.com/GNOME/gnome-control-center/blob/main/panels/system/datetime/cc-tz-dialog.c)
as an interaction reference (word matching, location selection); no GTK or
GWeather dependency is imported. Map geometry provenance and transformation are
recorded in [assets/README.md](../assets/README.md). Coordinates come from the
pinned IANA `zone.tab`; they are representative points, not zone polygons.

Screenshots use LodePNG from the pinned LVGL tree. Its
[zlib license notice](../licenses/lvgl-lodepng.txt) ships with the project.

The login QR image uses Project Nayuki's QR Code generator from the pinned
LVGL tree. Its [MIT notice](../licenses/lvgl-qrcode.txt) ships with the project.
