# Local Wi-Fi firmware preparation

Wi-Fi firmware is a separate runtime input, never a source/bundle input. The
supported profile is `ar6014-nwm-11264`: SDIO 0271:0201, chip 0d000001, BMI version
2300006f / type 2. Bootstrap, scanning, WPA2 and traffic have hardware evidence on
the documented 3DS XL. Other profiles stop before speculative uploads; see
[current status](STATUS.md) and [evidence](TESTING.md).

The four exact blob sizes/hashes are in `config/firmware-profiles.json`, sourced
from the [pinned extractor](https://github.com/Octoblimp/Android-Eclair-3DS/blob/3227b806deb5bd1a3ba1a03fb4fc94a5bab23162/scripts/extract_n3ds_firmware.py).
No firmware is downloaded. A different NWM version is accepted only if all four
blobs have these exact hashes. No calibration data is fabricated or substituted.

## Copy only the NWM module using the installed GodMode9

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
   bounds backwards-LZSS decompression to 8 MiB. It validates all four hashes
   before any output. No files are written without `--out`.
6. Once the check passes, create only the project firmware parent directory,
   then extract to the exact runtime profile directory:

   ```sh
   mkdir -p /Volumes/Depth/3ds/firmftp/firmware
   python3 tools/firmware.py '/Volumes/Depth/gm9/out/your-nwm-file.app' \
     --out /Volumes/Depth/3ds/firmftp/firmware/ar6014-nwm-11264
   ```

   Existing identical sets are accepted; differing files, symlinks, unrelated
   output directory names, and repository/bundle destinations are refused.
   Only the four verified blobs are published. Firmware remains separate from
   `prepare_sd.py`, source archives and release bundles.

If extraction fails, return the error and file byte size/SHA-256 if requested.
Do not send the module, blob bytes, screenshots containing secrets, or a full
card/NAND dump. A mismatch needs investigation, never a forced accept switch.

## Extraction provenance and limits

The pointer-table layout (end/start at 0x00100000) and four expected digests come
from the pinned Android3DS extractor; no source module was redistributed. Local
parsing is stricter about section bounds, title ID, file sizes and destinations.
Backwards-LZSS semantics were cross-checked against [GodMode9 codelzss.c](https://github.com/d0k3/GodMode9/blob/f3b9ec7a50b8c8459f62b87bfd7b7214b6f6bda2/arm9/source/game/codelzss.c).
The donor Python decompressor's speculative invalid-reference clamp is not used.
GodMode9 is GPL-3.0; the extraction reference repository is Apache-2.0; these are
source/specification observations, not imported implementations. Host tests use
synthetic modules/blobs, so passing them is not verification of the user's NWM.
