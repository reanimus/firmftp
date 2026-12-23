# Cryptographic backend

firmftp uses TF-PSA-Crypto 1.3.0 at
`1161f3fc92b07e4d9f88a80ea735891de20308a7`, through the public PSA Crypto API.
Mbed TLS 4.3.0 adds a verified HTTPS client for manual software updates. There is
no persistent-key or operating-system runtime; FTP remains plaintext.
The upstream supplicant still owns WPA constructions and negotiation; this port
replaces its primitive adapters, not its handshake logic.

## CPU ownership and configuration

`include/wifi_crypto_config.h` selects the algorithms and resource bounds.
Each CPU owns a separate PSA instance, called only from application context.
`psa_crypto_init()` is idempotent; adapters call it before first use and propagate
failure. Failed initialization can be retried. Live contexts and key handles never
cross IPC, enter a file or move between CPUs.

- ARM9 uses SHA-256 for NAND/save/firmware validation. PSA initialization also
  seeds its internal HMAC_DRBG with SHA-256; no AES cipher is selected there.
- ARM11 additionally exposes SHA-1 and AES-128 ECB for the supplicant, with the
  internal CTR_DRBG supplying cryptographic random bytes. TLS additionally uses
  ECDH over X25519/P-256/P-384, ECDSA P-256/P-384 and RSA signature
  verification, SHA-384/512, HMAC, the TLS 1.2 PRF, HKDF extract/expand for
  TLS 1.3, AES-GCM with 128- and 256-bit keys, and ChaCha20-Poly1305.
- ARM9 retains four fixed volatile key slots with 16-byte static buffers. ARM11
  has sixteen fixed slots with 1024-byte buffers for bounded TLS/PSA key imports.
  An updater connection holds at most five at once, under either TLS version:
  the host TLS suite passes with the count lowered to five and fails at four.
  A TLS 1.3 key update stays within that, because it takes the next key before
  releasing the one it replaces and changes one direction at a time.
  ARM9 does not import keys. ARM11 adapters own each imported AES handle until
  deinitialization, including error paths. Exhaustion fails the operation;
  storage never grows dynamically or spills onto SD/NAND.
- Persistent storage, its file backend, OS entropy and threads are disabled.
  Asymmetric primitives are enabled only on ARM11 for the HTTPS client. Hash state is inline. The supplicant's tiny handle
  wrappers use its existing bounded arena; PSA key material uses static slots.

`source/digest.c` preserves the existing SHA-256 wrapper and wire/file digests.
It aborts operations before erasing their state; snapshots use PSA cloning.
`source/wpa_port/ff_wpa_crypto.c` retains the upstream primitive interface. Its
AES temporary output preserves in-place callers while keeping PSA buffers
non-overlapping. The exclusive-buffer configuration assumes the existing single
application owner, not concurrently mutable buffers from an untrusted process.

## Entropy and random-generator lifetime

`source/crypto_entropy.c` collects bounded samples from alternating console PRNG
lanes, checking repeated lane values, I/O failure, cancellation and a two-second
outer deadline. These checks detect gross failure; hardware entropy quality has
not been measured. Trust in these registers as an entropy source is a platform
assumption, not a conclusion from the health checks.

`source/crypto_native.c` implements the library's custom entropy callback. ARM9
reads the existing PRNG getters directly. ARM11 uses a dedicated cache-line-sized
IPC output and refuses a busy owner without issuing a command. Accepted commands
retain ownership until completion, with the existing independent PXI terminal
deadline. No filesystem operation is recursively polled to obtain entropy.
The upstream entropy accumulator hashes raw samples before seeding its DRBG.
No timestamp, constant seed-register value or host-provided pool substitutes for
failed device entropy.

PSA owns the generator for the CPU's lifetime. ARM11 frees it after final
diagnostics and unmount, immediately before poweroff. Authentication cleanup destroys
session state and keys but does not reset the shared generator. Automatic reseed after the configured 10,000-request interval
uses the same bounded source; inability to obtain entropy fails the random request
and authentication attempt. A new association uses new generator output, rather
than recreating an application-owned DRBG from a copied seed.

The separate TCP/IP seed material still comes from 64 fresh device reads,
conditioned with SHA-256. Its former additional one-shot DRBG is unnecessary:
this material no longer seeds the supplicant generator. Open/WEP profiles still
obtain fresh TCP/IP seed material. Monotonic clock values are never entropy.

## Reproducible source selection

The clean upstream submodule and `libraries/tf-psa-crypto.upstream.json` pin the
selected source/header/license files. Preparation copies and hash-checks these
files offline, as with the other dependencies. Unselected algorithms are not
silently enabled by the broader upstream checkout.

Upstream's supported build system is CMake. Our existing selected-source Make
integration compiles the minimal subset, including upstream configuration checks.
The five generated dispatch/configuration files are checked in under
`libraries/tf-psa-generated/` with exact hashes and generator/framework identities
in `libraries/tf-psa-generated.json`. Normal builds need no new Python packages,
CMake, code generation or network access. To reproduce the generated files, use
an isolated Python 3.9+ environment with Jinja2 3.1.6 and jsonschema 4.25.1:

```sh
python3 tools/generate_psa.py
python3 tools/dependencies.py --verify-source
```

The generator check compares exact output and never modifies the upstream tree.
When upgrading, review/reproduce those artifacts and update their identities
alongside the gitlink, inventory, configuration and tests. Keep upstream notices.

## Validation scope

Host checks exercise the actual backend and supplicant: independent hash and AES
vectors, hash clone/abort/erasure, initialization failure and retry, fixed-slot
exhaustion/reuse, in-place AES, WPA four-way/group exchanges, malformed frames,
and bounded entropy/native IPC failures. Synthetic host entropy is in a test-only
translation unit; it is never part of a FIRM.

Both native variants require FIRM/ELF/map and stack review after source changes.
The debug provider has a scoped hardware pass for operator-confirmed cold launch,
NAND firmware and saved-network loading, WPA2/AES authentication, DHCP, one
group-key renewal, mDNS and a hash-verified download after that renewal. Exit
diagnostics show clean service teardown; homebrew FTPd was reachable afterward.
Migration validation is complete at this scope: host tests, both native builds,
and the debug hardware checks above are accepted as sufficient. Controlled
reconnection and a release-specific hardware smoke were not run for this migration;
they are coverage limits, not outstanding acceptance gates. Final log-close/poweroff
success and normal boot were not separately operator-confirmed. Earlier Mbed TLS
hardware results do not establish additional coverage for this provider.

## Manual updater TLS

[Updates](UPDATES.md) defines trust roots, host/date verification, deadlines,
resource limits and failure behavior. TLS shares the application-owned PSA
instance with Wi-Fi; its ephemeral keys are released on completion/cancellation.
The expanded configuration and DSP code placement require a hardware smoke;
prior Wi-Fi results do not establish updater hardware coverage. The updater's
own ciphers and hashes (AES-GCM, ChaCha20-Poly1305, SHA-384/512, ECDSA and DER
parsing) run from that DSP mapping too. Primitives shared with Wi-Fi, such as
AES, SHA-1/256, HMAC and the random generator, stay in AXI. TLS 1.3 and the
ciphers added with it have host and build coverage only; see the
[validation boundary](UPDATES.md#validation-boundary).
