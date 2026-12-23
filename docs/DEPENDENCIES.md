# Dependency submodules

Initialize a source checkout once (this is the explicit network operation):

```sh
git submodule update --init --recursive
make deps
```

`git clone --recurse-submodules` is equivalent for a new clone. Normal builds and
host tests never fetch a branch or update submodules. They verify pins and prepare
exact selected source files offline before compiling. CI checks out submodules
recursively and builds the two pinned host tools from their checkouts.

| Submodule | Pinned commit | Use |
| --- | --- | --- |
| `upstream/libn3ds` | `ccbb6a94d60bea2e6a1901263251636b192bad3f` | Native platform foundation |
| `upstream/libn3ds/libraries/fatfs` | `1cb54bc00235c93b33c76b0de4267bc10015562d` | Donor's existing nested submodule |
| `upstream/lwip` | `a33328d0ee94ad4d4656dcf80cc60b83cba941e2` | TCP/IP stack |
| `upstream/tf-psa-crypto` | `1161f3fc92b07e4d9f88a80ea735891de20308a7` | TF-PSA-Crypto 1.3.0, selected PSA crypto and platform sources |
| `upstream/mbedtls` | `eafb4a72592addfd5ba1326caad2f3e9adef49ad` | Mbed TLS 4.3.0 client/X.509; its crypto submodule matches our existing pin |
| `upstream/wpa_supplicant` | `4c3c58ba96d2f7984e236d0bb25a08d3464e4243` | Hostap security state machine and helpers |
| `upstream/ctr_firm_builder` | `3dd773dfe331962d073876b26ddcd38b3e79294e` | CI FIRM packaging tool |
| `upstream/dma330as` | `61a8748b67eabc74b76af93af9bb3fcf83d5667e` | CI DMA microcode assembler |

lwIP is pinned to a reviewed 2.2.2 development snapshot, not a released 2.2.2
version. The entire existing source selection advances together, including
non-security fixes. Upstream handles mDNS removal timers; our patch retains
queued truncated-query cleanup. A separate two-line patch corrects the IPv4
short-packet statistics macro. Enabled protocols and pool sizes are unchanged.

The supplicant pin is a forward development snapshot, not a numbered release.
All 266 previously selected files advance together, including non-security
changes and PTK-buffer forced erasure. The native-include patch, extracted OS
helpers, adapters and enabled feature set are unchanged. See the
[assessment](DEPENDENCY-ASSESSMENT.md#wpa_supplicant-full-selected-snapshot-upgraded)
for release ancestry and validation scope.

TF-PSA-Crypto replaces the old Mbed TLS subset. Its pinned framework generates
five checked-in, hash-verified glue files; normal builds do not run the generators.
Its nested ML-DSA submodule is not compiled. The selected primitive adapters,
CPU configurations, RNG/key lifetimes and regeneration procedure are described
in [Cryptography](CRYPTO.md). TinyCrypt is no longer selected or linked.

The nested wf-fatfs pin includes the [R0.16 errata](https://elm-chan.org/fsw/ff/patches.html)
through patch 1, including the updated Unicode conversion tables and routines.
The DBCS table optimization does not affect our single-byte code page 437.
Its generated `ff.c` receives the
[official R0.16 patch 2](https://elm-chan.org/fsw/ff/patch/ff16p2.diff), adapted
only for the fork's source path and load-helper context. A separate local patch
validates cluster size before the fork calculates its cached shift, avoiding
`__builtin_clz(0)` on malformed volumes. Contiguous I/O and other enabled fork
optimizations remain intact. exFAT stays disabled; including the full upstream
patch does not enable it. The original inventory hashes remain upstream hashes;
patch and final-file hashes are recorded in the preparation recipe. The local
[SD clean shutdown protocol](ARCHITECTURE.md#sd-clean-shutdown) is separate
from those upstream patches.

## Clean upstream trees and local patches

Submodules stay at upstream commits. Local platform/security changes remain in
`patches/libn3ds-platform.patch`, `patches/libn3ds-app-stack.patch`,
`patches/libn3ds-sd-eject.patch`, `patches/fatfs-r016-patch2.patch`,
`patches/fatfs-cluster-validation.patch`, `patches/fatfs-incremental-space.patch`,
`patches/fatfs-volume-state.patch`, `patches/lwip-mdns.patch`,
`patches/lwip-ip4-stats.patch`, `patches/lwip-sntp-validation.patch`,
`patches/wpa_supplicant-native-includes.patch` and
`patches/mbedtls-tls13-key-update.patch` in the
main repository. `libraries/dependencies.json` records their hashes and expected
patched-file hashes; `libraries/*.upstream.json` records original selected files.

`tools/dependencies.py` copies only those selected files into ignored
`libraries/libn3ds`, `libraries/lwip`, `libraries/mbedtls`,
`libraries/tf-psa-crypto` and `libraries/wpa_supplicant`, then applies the patches.
All generated files must match the recorded hashes before compilation. The
selected inventory and CPU configuration determine compiled algorithms; checking
out full upstream trees does not silently enable additional features.

```sh
python3 tools/dependencies.py --verify-source
```

This reconstructs and checks every selected file against the actual pinned
submodules and patches, even when a verified generated copy already exists.
The ARM11 source selection excludes the donor `fcram.cpp`: ordinary and aligned
FCRAM allocations use newlib. The VRAM allocator remains compiled. The platform
patch disables donor heap wrappers when project-owned aligned-allocation guards
are enabled, while retaining donor stack guards and panic diagnostics.

`libn3ds-new3ds.patch` hooks early clock and L2 setup, selects the outer
cache policy in the MMU and synchronizes buffer publication in PXI.
Apply it after the FCRAM image and stack patches. See
[cache ownership](ARCHITECTURE.md#new-model-startup-and-cache-ownership).

The ARM9 IPC dispatcher now lives in owned `source/arm9/ipc_dispatch.c`, with
its upstream notice retained. The platform patch keeps only the forwarding
`IPC_handleCmd` entry point in the donor dispatcher file; command definitions
and PXI queuing remain in the patch. The `fs.h` implementations live in owned
`source/arm9/filesystem.c` and `source/arm11/filesystem_ipc.c`, with upstream notices
retained; the donor `fs.c` translation units are empty. FatFs sources,
configuration and native disk I/O remain selected from the pinned/patched library.

Current file hashes and patch membership are defined by
`libraries/dependencies.json`.

The [dependency assessment](DEPENDENCY-ASSESSMENT.md) separates reproducibility
from maintenance status and advisory applicability to the enabled code.

Wrong revisions, modified tracked upstream files, unexpected generated files,
changed patch hashes and altered generated sources fail visibly. The tool never
resets a checkout or overwrites edited generated files. `.DS_Store` metadata is
ignored. It can fill missing files after an interrupted preparation.

When maintaining a local patch, preserve edits in a separate working copy,
update the patch and its recipe hashes, then move the old generated directory
aside before preparing the replacement. Review the regenerated diff and run host
and native checks. Do not depend on uncommitted edits inside a submodule. When
upgrading upstream, update the gitlink, dependency pin, original-file inventory
and patch recipe together; no automatic latest-version selection is provided.

## Offline source archives and rollback

Complete source bundles still contain the exact prepared library files, original
hash inventories, pins and local patches. They can build offline without Git or
upstream checkouts: preparation verifies the supplied file hashes rather than
fetching dependencies. Git internals and unused upstream content do not enter the
source archive. A plain `git archive` of the main repository omits submodules and
generated libraries; use `make package` / `make package-release` for a complete
source distribution.

The original vendored baseline remains in commit `31e3b51`. Switching between
layouts can encounter ignored generated files or populated submodule directories;
preserve local work and use a separate worktree/clone for the old baseline rather
than force-cleaning the current checkout. Submodule commits and main-repository
patches together define the new rollback state. Existing hardware-tested FIRM
bundles and SD contents are unchanged by this repository migration.

LVGL 9.6.0 supplies the minimal dual-screen software renderer. Its pin is in
`dependencies.json`, source hashes in `libraries/lvgl.upstream.json`, and native
compilation selection in `arm11/lvgl.mk`. Sources retain upstream notices; the
MIT license is copied to `licenses/lvgl.txt`. DSP executable mapping and bounded
touch SPI changes are reproducible `libn3ds-lvgl.patch` / `libn3ds-touch.patch`
entries in the dependency recipe. See [interface](INTERFACE.md).

The incremental-space patch adds a mounted-volume FAT16/32 scan step and two
per-volume cursor/count fields. It counts one sector per call, tracks mutations
to the scanned prefix through `put_fat`, resets on remount and disables on I/O
failure. Existing blocking `f_getfree` behavior remains available. The ARM9
application loop is its sole caller; cached UI IPC never performs the scan.

## Updater dependency inputs

The Mbed TLS selection is hash-verified through `libraries/mbedtls.upstream.json`.
Its three generated configuration-check headers are checked in under
`libraries/mbedtls-generated` and verified against the pin/hash inventory. To
regenerate after a reviewed upgrade, initialize that submodule's pinned framework
and crypto dependencies, run `python3 scripts/generate_config_checks.py` inside
`upstream/mbedtls`, then copy `library/mbedtls_config_check_*.h` and update the
inventory. No generators or network fetches run implicitly in normal preparation.

`patches/mbedtls-tls13-key-update.patch` adds what Mbed TLS 4.3.0 lacks for a
TLS 1.3 KeyUpdate: accepting one from the peer, and sending the reply RFC 8446
requires before further application data. It changes `include/mbedtls/ssl.h`,
`library/ssl_msg.c`, `library/ssl_tls.c` and `library/ssl_tls13_keys.[ch]`,
and reuses the library's own key-derivation and record functions. When a
later pin brings upstream support, drop the patch;
`tests/host/tls_key_update.c` states the required behavior independently of
either implementation. See [key updates](UPDATES.md#key-updates).
The eight public CA roots, source pin and license are recorded in
`config/update-ca.*` and `licenses/update-ca.txt`; `tools/update_ca.py` verifies
and embeds them offline. Do not replace these with a host's private trust store.

The timezone-map prototype enables LVGL's SVG Tiny parser, matrix/vector drawing,
image widget and snapshots, plus its pinned ThorVG software rasterizer. The
ThorVG MIT notice is included in `licenses/thorvg.txt`. No GPU, animation or
separate ThorVG SVG/Lottie parser is enabled. `lvgl-thorvg-features.patch` makes
loader feature macros absent when disabled (ThorVG uses `#ifdef`);
`lvgl-snapshot-null.patch` returns a pointer-typed NULL from snapshot validation.
The native C++ compilation excludes the libn3ds include directory to avoid its
unrelated `memory.h` shadowing the standard library header. No donor header is
changed. `libn3ds-fcram-code.patch` maps the bounded image RO/X and RO/XN before
cache/constructor startup. All modifications are recipe/hash checked.
