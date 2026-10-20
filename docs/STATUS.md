# Current status

The review fixes are committed in **`6a23b22`**. The review-validation artifacts
use build input `ac6ba6670f88`; the [release table](RELEASE.md#hardware-tested-baseline)
is the authoritative source for filenames, sizes and hashes. Documentation-only
cleanup after that commit does not change or relabel those immutable binaries.
The working tree also implements the practical [storage timeout policy](STORAGE-TIMEOUTS.md);
its ordinary-card regression passed; see the scoped result below.

## Current deployment and evidence

**`firmftp-release-d44726cacf87` is deployed for STORAGE-TIMEOUTS-001.** Its
payload hash was verified after copying to the regular SD. Existing configuration,
firmware, keys, boot.firm and payloads were verified unchanged. Known-good release
`ac6ba6670f88` remains on the card for rollback. The focused
[request](../TEST_REQUEST.md) covers ordinary transfers, overwrite/resume, deletion
and clean shutdown. The [scripted result](../tests/hardware/STORAGE-TIMEOUTS-001-result.json)
passed, with orderly shutdown logged and a maximum FTP filesystem operation of
11 ms. The one filesystem error was the expected out-of-range resume rejection
(554); readback confirmed unchanged contents. The operator also confirmed
Transmit overwrite, cold launch and normal boot afterward. STORAGE-TIMEOUTS-001
is complete; no repeat is requested.

The following evidence belongs to the earlier `ac6ba6670f88` baseline:

| Evidence | Result and limits |
| --- | --- |
| Host/build | 35 C sanitizer runs, 203 Python tests, formatting for 124 owned files, dependency reconstruction and debug/release FIRM/ELF/map/CPU/ABI checks passed. [Record](../tests/hardware/REVIEW-HARDENING-003-build.json). |
| Debug regression | Confirmed cold launch; ten binary/ASCII jobs, cancellation/QUIT and integrity passed. AP loss recovered in 68.558 s; old sessions invalidated, writes relocked and renewed transfers passed. Both retained files matched on SD; clean shutdown/normal boot confirmed. Saved network from NAND, firmware from SD. [Record](../tests/hardware/REVIEW-VALIDATION-001-result.json). |
| Release/NAND smoke | Confirmed cold launch; NWM v11264 loaded from NAND with one key-database entry applied. Saved WPA2/DHCP connected after one failed attempt/retry. One binary/ASCII round and SD readback passed; clean shutdown/normal boot confirmed. No ERROR logs or filesystem errors. [Record](../tests/hardware/REVIEW-RELEASE-001-result.json). |

These are scoped results on the documented 3DS XL / Luma3DS 13.4 and Omada
WPA2/AES network. The latest release has no new long soak or AP-loss run; the
recent recovery result belongs to debug `ac6ba6670f88`. Legacy Wi-Fi and
earlier long-soak results retain their original artifact scopes in
[release evidence](RELEASE.md#hardware-evidence).

## Implemented review fixes

- Recovery checks live resource ownership; historical I/O failures alone do not
  prevent reconnection. Failed native closes remain a terminal ownership hazard.
- Control/passive accepts tolerate lwIP allocation failure. Upload EOF preserves
  storage completion after later data-socket failure; graceful control close
  drains unread input before FIN.
- ARM9 validates IPC command shapes, shared-memory ranges, output capacities and
  bounded paths. Configuration/firmware scalar outputs own full cache lines.
- Malformed beacon contents are discarded/count before observers; firmware
  framing and state errors retain strict checks.
- lwIP random seeding uses a one-way derivative of private entropy.
- Packaging preserves the active test request and derives bundle inventories from
  canonical manifests. Payload cleanup history has a verified refresh tool.

## Next work

[Maintenance](MAINTENANCE.md) distinguishes unresolved correctness questions,
review candidates, refactoring, optional hardware coverage and feature expansion.
The fragmented-file measurement completed: a local diagnostic deletion took
54.776 seconds and succeeded. Ten-minute whole-file operation budgets and
coordinated FTP/logging waits are now implemented. See [storage timeouts](STORAGE-TIMEOUTS.md)
for the calculation, scope and unmeasured cases. The original hardware-tested
release retains its broader confirmed baseline; the new release has passed the
scoped ordinary-card regression, including the operator confirmations.

There is no remaining M0–M6 implementation checklist. Original launch-count and
soak targets remain historical evidence boundaries, not automatic repeat-test
requests. The [archived status narrative](history/STATUS-2026-10-20.md) preserves
prior experiments, superseded builds and their contemporaneous conclusions.
