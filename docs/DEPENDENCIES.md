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
| `upstream/lwip` | `77dcd25a72509eb83f72b033d219b1d40cd8eb95` | TCP/IP stack |
| `upstream/tinycrypt` | `cf24c907a61c01bc2c4e1ee0ae24457c27a840a2` | SHA-256 and utilities |
| `upstream/mbedtls` | `e185d7fd85499c8ce5ca2a54f5cf8fe7dbe3f8df` | Official Mbed TLS 3.6.5, selected SHA-1/AES/CTR_DRBG sources |
| `upstream/wpa_supplicant` | `9c6ac75f731cf64f7b91af95325caa1a49f9676e` | Hostap security state machine and helpers |
| `upstream/ctr_firm_builder` | `3dd773dfe331962d073876b26ddcd38b3e79294e` | CI FIRM packaging tool |
| `upstream/dma330as` | `61a8748b67eabc74b76af93af9bb3fcf83d5667e` | CI DMA microcode assembler |

Mbed TLS has its own pinned `framework` submodule. Recursive initialization
fetches it, but none of its files are selected or linked by firmftp. References
such as Calico, Android-Eclair-3DS and open_agb_firm remain provenance records;
they are not extra runtime dependency checkouts. The official Mbed TLS source
matches all 22 files originally imported through Android-Eclair-3DS byte-for-byte.
Original provenance remains recorded alongside that verification.

## Clean upstream trees and local patches

Submodules stay at upstream commits. Local platform/security changes remain in
`patches/libn3ds-platform.patch`, `patches/lwip-mdns.patch` and
`patches/wpa_supplicant-native-includes.patch` in the
main repository. `libraries/dependencies.json` records their hashes and expected
patched-file hashes; `libraries/*.upstream.json` records original selected files.

`tools/dependencies.py` copies only those selected files into ignored
`libraries/libn3ds`, `libraries/lwip`, `libraries/tinycrypt`,
`libraries/mbedtls-sha1` and `libraries/wpa_supplicant`, then applies the patches.
All generated files must match the recorded hashes before compilation. This
preserves the previous compiled file set: checking out full upstream trees does
not silently enable additional source files or algorithms.

```sh
python3 tools/dependencies.py --verify-source
```

This reconstructs and checks every selected file against the actual pinned
submodules and patches, even when a verified generated copy already exists.
The ARM11 source selection excludes the donor `fcram.cpp`: ordinary and aligned
FCRAM allocations use newlib. The VRAM allocator remains compiled. The platform
patch disables donor heap wrappers when project-owned aligned-allocation guards
are enabled, while retaining donor stack guards and panic diagnostics.

Current file hashes and patch membership are defined by
`libraries/dependencies.json`.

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
