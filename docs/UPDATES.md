# Manual software updates

Choose **Server → Check for updates** while connected. There is no startup,
periodic or reconnect check. The dialog shows the installed and latest versions and the result.
When a newer stable release is available, **Install update** is an explicit
confirmation to replace this application's SD payload. Closing the dialog/B
cancels a check or download. Once the SD installation has been submitted it must
finish; Power off still drains it before shutdown. Successful installation requires
powering off and launching again; it does not execute the downloaded image.

This uses the existing Internet route and DNS resolver, not a LAN update server.
The RTC must have a plausible, correct UTC date for certificate verification.
A clock more than a day older than the running version's release date is
refused before any connection; see [the clock floor](#clock-floor).
Use **Sync time** if the clock is wrong. A network/verification failure leaves the
running service usable and does not silently disable certificate checks.

## Destination and storage transaction

The ARM9 entry stub copies the bounded boot argument before runtime/TCM reuse.
The supported handoff is `r0=argc`, `r1=argv`, low 16 bits of `r2=0xBEEF`;
`argv[0]` is a NUL-terminated SD path. The [pinned source reference](REFERENCES.md#updater-boot-and-transport-references)
is Luma3DS v13.4's `arm9/source/chainloader.c` and its boot9strap-compatible
entry convention. fastboot3DS uses the same argc/argv/magic convention. ARM11 does not receive or
retain a loader-owned pointer. `sdmc:/` and `sd:/` normalize to the native SD
volume. Other volumes, missing/truncated arguments and ambiguous path components
cannot be installed to. ARM9 checks that the loader path exists and is a file.
An invalid or missing launch path offers a warning and a separate **Download**
confirmation for `sdmc:/luma/payloads/firmftp.firm`. The dialog omits paths and
fits without scrolling. Other storage inspection errors fail the check.
The fallback requires an existing `luma/payloads` directory. Its confirmation
warns that any existing `firmftp.firm` will be replaced; directories are refused.
Normal installation
still replaces the verified loader file. No fallback happens silently if that
file disappears or changes after confirmation.

ARM9 owns the destination; installation IPC carries no caller-selected path.
A separate fixed command explicitly authorizes only the fallback destination.
For the loader destination, it reads the existing file and requires a FIRM containing this
running build's NUL-terminated build identity. This prevents replacing a different
payload moved into that path, including an ordinary Luma `boot.firm`. It is a
local identity guard, not a signature or proof against an authenticated user who
can already replace arbitrary SD files. The filename stays unchanged, even if it
contains an older build ID; use the displayed version to identify the software.

The updater uses a separate local authorization, like Settings Save; it neither
requires nor changes FTP's write-unlock state. Existing file/ancestor locks still
apply. The settings IPC owner arbitrates the transaction with FTP and logging:

1. Download the complete, bounded image into ARM11-owned aligned heap memory.
2. Verify its manifest hash, size, FIRM layout, entrypoints and section hashes.
3. ARM9 revalidates the image and backup absence, and checks the running identity
   for normal replacement or file/directory status for the confirmed fallback.
4. Exclusively create `<launch-path>.update-tmp`, write, sync and close it.
5. Reopen/read it and verify the full hash again.
6. Use the shared replacement routine with `<launch-path>.update-bak`, checking
   rename, rollback and backup cleanup results before reporting success.

Buffers stay owned until the accepted ARM9 operation completes, including after
network loss or shutdown. The filesystem request has the existing ten-minute chain
operation budget. Unknown temporary/backup files are never adopted or deleted.
An ambiguous failure keeps recovery names; inspect them from another payload or
on the computer. The previous file is preserved until publication, but FAT
renames are **not power-loss atomic**. Keep power connected during installation.
No NAND/FIRM partitions or bootloader configuration are modified. The explicit
fallback confirmation authorizes replacing whichever file occupies that fixed
filename; normal replacement retains the running-build identity guard.

## Transport and trust

`source/network/net_https.c` runs one nonblocking raw-lwIP request in application
context. Mbed TLS 4.3.0 (`eafb4a72592addfd5ba1326caad2f3e9adef49ad`) uses the existing
TF-PSA-Crypto 1.3.0 pin, with one checked-in patch for
[TLS 1.3 key updates](#key-updates). The client offers TLS 1.3 and TLS 1.2 with the
[suites below](#protocol-and-cipher-suites); certificate chain, DNS hostname
and validity dates are required in both. Public roots
are selected from the pinned Mozilla/Certifi input in `config/update-ca.json`;
`config/update-ca.pem` and its MPL-2.0 notice are shipped as source. Normal builds
verify the selected hash and generate the embedded header offline. SD settings
cannot override roots, URLs or verification. Update the trust bundle through a
reviewed release when required by CA rotation.

Only `github.com`, `release-assets.githubusercontent.com` and
`objects.githubusercontent.com` HTTPS URLs are accepted. There are at most four
redirects; HTTP downgrades, userinfo and alternate ports are refused. HTTP parsing
bounds headers to 8 KiB, URLs to 2048 bytes, the manifest to 1024 bytes and the
FIRM to 4 MiB. Duplicate length/encoding fields, conflicting framing, compressed
responses, unexpected trailers and truncation fail. Receive buffering is 32 KiB; the 2 KiB plaintext and 2 KiB redirect scratch
buffers also belong to the heap transaction, not the application stack.
Both native modes enforce a 512-byte adapter frame limit.
TLS consumes before TCP acknowledges those bytes. Thirty seconds without progress
or five minutes per GET ends that manual attempt. Redirect URLs/tokens, TLS
records and credentials are never logged. All deadlines use monotonic time;
certificate checks alone use UTC.

The CA-authenticated manifest authenticates the expected digest. A digest from an
unauthenticated source would not be sufficient. There is no independent release
signing key or automatic downgrade/replay installation: semantic stable versions
must be strictly newer than `include/release_version.h`.

## Protocol and cipher suites

The client offers TLS 1.3 first and TLS 1.2 for servers without it. Every
choice combines an ephemeral key exchange with an authenticated (AEAD) cipher.
`net_https.c` lists them in this order of preference; the server makes the
final choice.

| Protocol | Ciphers, most preferred first | Key exchange | Server certificate |
| --- | --- | --- | --- |
| TLS 1.3 | ChaCha20-Poly1305, AES-128-GCM, AES-256-GCM | X25519, P-256, P-384 | ECDSA (P-256, P-384) or RSA |
| TLS 1.2 | ChaCha20-Poly1305, AES-128-GCM, AES-256-GCM | ECDHE over the same groups | ECDSA (P-256, P-384) or RSA |

ChaCha20-Poly1305 leads because the ARM11 has no AES instructions: its AES is
table-driven, so timing varies with the key and data. CBC suites, static RSA
key exchange and finite-field DHE are not compiled in.

TLS 1.3 authenticates the server by certificate only. Pre-shared keys, session
tickets, resumption and early data are not compiled in, since every request
opens one fresh connection; a ticket the server sends is read and discarded.
TLS 1.2 has no renegotiation.

### Key updates

A TLS 1.3 server may replace its traffic keys at any point after the
handshake. Mbed TLS 4.3.0 rejects that message, so
`patches/mbedtls-tls13-key-update.patch` adds it. When the server's KeyUpdate
arrives, the client derives the next receive keys and the download continues
under them; any number may arrive. A KeyUpdate that is malformed, or that does
not end its record, ends the connection with the alert RFC 8446 names for it.

If the server also asks the client to update, the client's own KeyUpdate goes
out ahead of the next data it sends, and that data uses its next keys. RFC 8446
section 4.6.3 requires the reply only before further application data. The
updater sends nothing after its one request, so on a console the reply is
never due and the download simply continues. The client never starts a key
update itself: a download is capped at 4 MiB, far below the amount of data any
of these ciphers may protect under one key.

### Downgrade protection

Someone on the path between the console and the server cannot make the two
settle for less than both support:

- **Protocol version.** A server that supports TLS 1.3 but answers in TLS 1.2
  marks its hello, as RFC 8446 section 4.1.3 requires. The client checks for
  that mark and stops with an `illegal_parameter` alert before any key
  exchange. Nothing older than TLS 1.2 is compiled in, and a failed connection
  is never retried at a lower version.
- **Cipher suite, group and signature.** Each side ties the handshake to the
  hello messages it saw, so a rewritten offer cannot complete in either
  version. Handshake and certificate signatures need SHA-256 or stronger.
- **Transport.** A redirect to plain HTTP, or to a host outside the three
  above, is refused.
- **Software version.** Only a strictly newer stable release is offered.

TLS 1.2 therefore serves only a server that has no TLS 1.3; it cannot be
forced on one that does.

With either log level at DEBUG, each verified connection, redirects included,
records what was agreed, for example
`Secured with TLSv1.3 TLS1-3-CHACHA20-POLY1305-SHA256`. The line names public
parameters only. Use it to confirm on a console which protocol was negotiated.

## Clock floor

Certificate validity is checked against the console's clock, which comes from
the RTC or from one unauthenticated NTP reply. A clock set too far back would
accept certificates that have since expired or been replaced. The updater
therefore refuses any clock earlier than one day before
`FIRMFTP_RELEASE_DATE` in `include/release_version.h`: software cannot be
running before it was released, so that date is a safe lower bound. Each
release moves it forward, which narrows the window with every update instead
of leaving a fixed date in old builds. The upper bound (year 2100) is
unchanged.

The one-day margin covers a console whose RTC holds local time and a release
cut early on its recorded date. A clock below the floor fails as **Could not
start HTTPS; sync the clock and retry**; it does not weaken or skip
verification. `tools/update_manifest.py` rejects a malformed or future date,
since a future floor would refuse every correct clock until it arrived, and
the host suite checks the checked-in value. A date that was not refreshed for
a release only weakens the floor, so the tag workflow reports it as a warning
rather than failing publication.

## Release publication

Stable tags must match the compiled `FIRMFTP_VERSION`.
Publication reuses an exact-commit candidate from successful formatting, host
tests and both native builds; see [release automation](RELEASE.md#tagged-github-releases). Its
`tools/update_manifest.py` verifies the release FIRM/ELFs and recorded artifact
hash, then creates `update.json` alongside the standalone FIRM and bundles:

```json
{"schema":1,"version":"1.1.0","size":1391616,"sha256":"<64 lowercase hex digits>"}
```

The size/hash above are illustrative, never copied into a real manifest. The
updater checks `https://github.com/reanimus/firmftp/releases/latest/download/update.json`
and derives the asset URL from the validated version:
`releases/download/vX.Y.Z/firmftp-vX.Y.Z.firm`. There is no manifest-supplied
arbitrary executable URL. Prereleases publish ordinary downloadable assets but
no stable updater manifest. SHA256SUMS includes the manifest. Upload remains a
draft until all assets have been uploaded, and published assets are not clobbered.

The pre-updater v1.0.0 release has no manifest. Until a release containing this
workflow is published, a manual check can report **No update manifest published
yet**. Adding this code does not publish a release or rewrite v1.0.0.

## Validation boundary

Host regressions exercise the production manifest/HTTP/FIRM validators, the
controller's consent/cancellation/buffer lifetime, native store failures and
readback, and real Mbed TLS over a loopback TCP/DNS shim. TLS cases include
verified redirects and fragmented/chunked data, wrong hostname, untrusted,
expired/future certificates, HTTP downgrade and truncated downloads, each under
TLS 1.3 and again under TLS 1.2. A second group completes a verified download
with every offered cipher suite and every key-exchange group one at a time,
including the repeated hello a TLS 1.3 server forces by requiring another
group, and checks that a server limited to a CBC suite, static RSA key
exchange, SHA-1 signatures or an unoffered group is refused.

Key-update cases download through the production client while an OpenSSL
server changes its keys mid-body, once and several times, for each TLS 1.3
suite. `tests/host/tls_key_update.c` then plays the server itself, with its
own key derivation, and opens what the client sends: it covers record
numbering, the client's reply and its timing, stalled writes, retired keys and
each malformed message, and an exchange in both directions with OpenSSL.
Downgrade cases put a proxy that rewrites the client's hello in front of a
real server, and answer the hello directly with the downgrade mark or an older
protocol version. Existing
raw-lwIP tests retain their actual TCP/IP coverage; the TLS transport shim is not
radio hardware. The operator reports successful upgrades as well as update checking
(HARDWARE_PASS for normal upgrade use). This does not establish every fallback
path, injected failure, power-loss outcome or model/version combination.

That hardware confirmation used TLS 1.2 with AES-128-GCM over P-256, the only
choice offered at the time. TLS 1.3, ChaCha20-Poly1305, AES-256-GCM and X25519
are HOST_TESTED and BUILD_VERIFIED; a console has not yet negotiated them
(HARDWARE_PENDING). One update check with the DEBUG line above settles it.
Key updates and the downgrade refusals have the same host and build evidence.
A console cannot provoke either, so they stay host evidence unless a release
server happens to send a key update during a download.

Version 1.3.0 introduces a code/assets FCRAM image at
0x27C00000–0x27E00000. Its validator accepts both this and the older constants-only
window, without admitting the intervening stack reservation. Earlier releases
which only accept 0x27F00000–0x27F80000 cannot install this layout via their
in-app updater; install v1.3.0 manually through SD or FTP. Versions 1.2.0 and earlier
will reject this update before publication; their existing payload remains intact.
After migrating, the v1.3.0 updater accepts the new image layout.

## Load-layout validation

Starting with v1.3.1, the validator follows Luma3DS `checkFirm` at
[`c7790ee1d795`](https://github.com/LumaTeam/Luma3DS/blob/c7790ee1d79574471f948e1078bb6f2c5c620e9b/arm9/source/firm.c#L60),
reviewed in the local checkout; these checks are also present in v13.4.
This replaces v1.3.0's project-specific linker windows. The build-time ELF/map
verifier still checks our actual image and memory permissions independently.

Nonempty sections may load within ARM9 RAM (`0x08000000–0x08100000`), VRAM
(`0x18000000–0x18600000`), DSP/AXI RAM (`0x1FF00000–0x1FFFFC00`), or FCRAM
(`0x20000000–0x28000000`), with exclusive upper limits. Destinations are word
aligned; section offsets and sizes are 512-byte aligned. Luma's inclusive
staging-buffer overlap rule is retained: no section may touch the interval from
`0x20001000` through that address plus 512 plus the sum of section sizes.

Empty slots, arbitrary section ordering, multiple sections in one region,
shared/overlapping sections, file gaps/trailers and a zero ARM11 entrypoint are
accepted as Luma accepts them. ARM9 must be nonzero; every nonzero entrypoint
must fall inside a loaded section, regardless of region. The copy-method field
is ignored by Luma's byte-copy chainloader and is not constrained here.

The updater additionally bounds each section read to the downloaded file and
checks sums without integer wrap. It retains whole-image and section SHA-256
checks and the separate 4 MiB download/resource limit. Accepting load addresses
is not executing them: installation writes the SD file, and the next chainload
owns its own heap, stack and memory layout. This change cannot alter validators
already installed in older releases; their documented manual migration remains
necessary.
