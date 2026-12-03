# Wi-Fi firmware loading and SD overrides

Wi-Fi firmware is a separate runtime input, never a source/bundle input. The
supported profile is `ar6014-nwm-11264`: SDIO 0271:0201, chip 0d000001, BMI version
2300006f / type 2. Bootstrap, scanning, WPA2 and traffic have hardware evidence on
Original 3DS XL and New 3DS XL. Other profiles stop before speculative uploads; see
[current status](STATUS.md) and [evidence](TESTING.md).

The four exact blob sizes/hashes are in `config/firmware-profiles.json`, sourced
from the [pinned extractor](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/scripts/extract_n3ds_firmware.py).
These are reference fingerprints, not an allowlist or a required NWM title
version. Different hashes cause one WARN at startup: “Wi-Fi firmware differs from
the tested version; compatibility may be affected”. The warning follows the normal
display/file level filters. DEBUG diagnostics record the actual sizes and hashes.
No firmware is downloaded. No calibration data is fabricated or substituted.

Main firmware may be 1–43,000 bytes, subject to valid Atheros compression and a
bounded expansion below the dataset address. The fixed bootstrap layout still
requires 488-byte database, 790-byte helper code and 56-byte helper data. Missing
files, invalid lengths/streams, target identity mismatches and unsupported protocols
remain errors. A warning does not certify authenticity or hardware compatibility.

The loader reads the installed NWM title from **SysNAND** when no SD blob is
provided. NWM v11264 has been tested with boot-initialized keys and with an
explicit SD key file; the latter does not prove that the file was necessary.
NAND NWM v11264 loading also has debug/release New 3DS XL cold-launch coverage.
Other models/crypto and older firmware variants remain unverified. The profile
name is a stable identifier, not a requirement for one NWM title version.

## Automatic NAND loading

The loader first checks the four filenames in
`sd:/3ds/firmftp/firmware/ar6014-nwm-11264/`. If **any** is present, all four must
form a valid SD override. A partial, unreadable or malformed override fails;
it does not silently switch to NAND. With none present (including an empty
folder), the loader reads only title `0004013000002d02` from SysNAND.

The NCSD partition walker permits a leading partition at sector zero, as
GodMode9's `ValidateNandNcsdHeader` does. It still rejects overlaps and extents
outside either the physical NAND or the header's declared size.

ARM9 temporarily mounts the decrypted CTRNAND FAT partition read-only, selects
the TMD boot-content record, and reads the corresponding NWM NCCH. The loader
checks TMD content-info hashes, the content hash, exheader/ExeFS/`.code` hashes,
section bounds and bounded decompression. These detect corruption and wrong keys;
they **do not implement Nintendo's RSA signature trust chain**. This is not a
claim to reproduce all OS validation or authenticate an attacker-modified title.
Unsupported crypto, ambiguous metadata and unsupported pool layouts fail visibly.
NAND is unmounted and temporary module buffers are released before radio upload
or FTP startup. It is never exported through FTP, and the disk adapter rejects
writes and trim even if an upper layer requests them.

### Console keys

The optional INI setting is:

```ini
nand_keys_path=sd:/gm9/out/aeskeydb.bin
```

This is GodMode9's `OUTPUT_PATH` plus `KEYDB_NAME`. Omission uses that default;
existing configurations need no edit. An override must be an absolute `sd:/`
ASCII filename of at most 111 characters, with no dot components, empty path
components, trailing dots/spaces, wildcards or other drive prefixes.

Use the unencrypted **AES key database** produced by your own GodMode9, not a
raw bootrom, OTP or NAND dump. GodMode9's `BuildKeyDb` produces unencrypted
32-byte `AesKeyInfo` records. The loader bounds the file to 16 KiB, validates
records before installation, and selects only unnamed retail/all-unit keys for
slots 04/05 (NAND X/Y/normal) and 2C (NCCH X). Complete NAND normal keys take
precedence over X/Y pairs. Other keys are ignored. Duplicate applicable entries,
malformed files and encrypted applicable records are rejected with a useful
error; encrypted databases must first be decrypted locally with GodMode9.

Missing file/directory leaves boot-initialized keys in place. Missing individual
entries also leave their slots unchanged; the subsequent hashes and decrypted
filesystem structure determine whether they work. Other SD errors fail. This
means a key dump may not be necessary on a compatible chainloader. The
implementation supports the tested retail 3DS XL models; development-key detection and
newer/seed/fixed-key NCCH crypto are not implemented.

The reader opens the key database read-only, installs volatile AES slots and
wipes its working key buffer. No keys travel over IPC, enter logs, or get copied
to bundles. DEBUG reports only the number of installed entries. Keep dumps out
of the repository. A full-SD FTP export exposes files in `gm9/out` like other
SD files; choose a narrower root if those files should not be served.

## Optional manual SD override

### Copy only the NWM module using the installed GodMode9

A GodMode9 payload already exists on the operator's card. These menu names were
checked against [GodMode9 f3b9ec7](https://github.com/d0k3/GodMode9/blob/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2/arm9/source/godmode.c)
and its [README](https://github.com/d0k3/GodMode9/blob/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2/README.md).
The installed version/menu wording may differ; no update is required.

1. Eject the card normally on the Mac, insert it into the fully powered-off
   console, and launch the existing **GodMode9** through Luma's START chainloader.
2. Open **[1:] SYSNAND CTRNAND**, then
   `title/00040130/00002d02/content/`. This is the NWM system module
   (title `0004013000002D02`). Reading this directory does not change NAND.
3. Select its `.app` content with A, then **NCCH image options...** and
   **Decrypt file (0:/gm9/out)**. If a further destination choice appears, choose
   **Decrypt to 0:/gm9/out**. This writes a decrypted COPY to the SD card.
   Do not choose in-place decryption, install, inject, delete, or a NAND write
   unlock. If the title/menu is missing or a write-to-NAND unlock is requested,
   stop and report that text. If multiple `.app` files are listed, retain their
   names and use the one recognized as NWM; do not guess a content ID.
4. Wait for the copy to complete, use GodMode9's normal HOME-menu power-off,
   then mount the card on the Mac. The decrypted `.app` should be under
   `/Volumes/Depth/gm9/out/`. Keep it there, outside this repository. No NAND
   backup, OTP, keys, console secrets, or firmware upload to chat is needed.
5. From this repository, substitute the exact copied filename and check locally:

   ```sh
   python3 tools/firmware.py '/Volumes/Depth/gm9/out/your-nwm-file.app'
   ```

   The helper accepts decrypted NCCH `.app`/`.cxi`, or extracted compressed or
   decompressed `.code`. It rejects encrypted/wrong-title/truncated inputs and
   bounds backwards-LZSS decompression to 8 MiB. It checks structure and identifies all four blobs
   before any output; differing reference hashes warn. No files are written without `--out`.
6. Once the check passes, create only the project firmware parent directory,
   then extract to the exact runtime profile directory:

   ```sh
   mkdir -p /Volumes/Depth/3ds/firmftp/firmware
   python3 tools/firmware.py '/Volumes/Depth/gm9/out/your-nwm-file.app' \
     --out /Volumes/Depth/3ds/firmftp/firmware/ar6014-nwm-11264
   ```

   Existing identical sets are accepted; differing files, symlinks, unrelated
   output directory names, and repository/bundle destinations are refused.
   Only the four structurally checked blobs are published. Firmware remains separate from
   `prepare_sd.py`, source archives and release bundles.

If extraction fails, return the error and file byte size/SHA-256 if requested.
Do not send the module, blob bytes, screenshots containing secrets, or a full
card/NAND dump. A hash mismatch is advisory; a structural or ambiguous-extraction failure needs
investigation and cannot be bypassed.

## Extraction provenance and limits

The native and host extractors select **type 4 by its slot**, not by its length
or fingerprint. They scan the decompressed `.code` on four-byte alignment for
this literal pool (addresses have `.code` base `0x00100000`):

| Offset | Value / end-then-start pointer pair |
| --- | --- |
| 0x00 / 0x04 | `0x00524c00` / `0x000003ed` |
| 0x10 / 0x14 | Main type 4 |
| 0x20 / 0x24 | Database |
| 0x28 | `0x0053fe18` |
| 0x2c / 0x30 | Stub code |
| 0x34 | `0x00527000` |
| 0x38 / 0x3c | Stub data |

Type 1/5 are not loaded. All selected ranges must be in-bounds, disjoint and
separate from the table. Duplicate pools fail. The operator supplied this layout
from their `nwm_pool.py` analysis of 194 releases (NWM v0 through v11264), following
GBATEK's literal-pool method. The older, unobserved layout is deliberately not
supported. Synthetic tests exercise the layout; the release survey is operator
analysis, not our physical-console evidence.

Native format/crypto references are pinned at GodMode9
[f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2](https://github.com/d0k3/GodMode9/tree/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2):

- `GodMode9/arm9/source/nand/nand.c`: NCSD partition selection, CID-derived counter, CTR decryption.
- `GodMode9/arm9/source/crypto/aes.c`: AES register/key FIFO sequence adapted in `nwm_native.c`, originally by megazig, alignment changes by d0k3; GPL-3.0.
- `GodMode9/arm9/source/crypto/keydb.h`, `GodMode9/utils/keydbutil.c`, `GodMode9/common/common.h`: key-record layout and dump path/unencrypted output.
- `GodMode9/arm9/source/game/ncch.c`, `GodMode9/arm9/source/game/tmd.c`, `GodMode9/arm9/source/game/codelzss.c`: section counters, content metadata and backwards-LZSS semantics.

The four reference digests remain from the pinned Android3DS extractor above.
No proprietary module or keys are redistributed. Native NCCH input is capped at
16 MiB, decompressed code at 8 MiB and main compressed firmware at 43,000 bytes.
The donor Python decompressor's invalid-reference clamp is not used. Host tests
use synthetic data and do not verify electrical access or AES on real hardware.

## Private dispatcher fault coverage

The ARM9 IPC entry validates aligned shared-RAM spans before passing buffers to
its private operation dispatcher. Host tests exercise the same dispatcher with
ordinary host RAM; the address predicate and entry rejection are tested
separately because host allocations are not 3DS FCRAM. FatFs/device shims inject
seek, read, short-read, key-file-open, device-init, close and unmount failures.
Read failures retain the handle for the caller's CLOSE; CLOSE attempts both file
close and private-volume unmount, reports cleanup failures, clears cached data
and invalidates readiness. Bounds and configuration-save restrictions reject
invalid operations before filesystem or AES access.

These checks do not exercise AES registers, successful NAND mounting, physical
media latency or inter-CPU cache behavior. No host test reads a console dump or
writes NAND.
