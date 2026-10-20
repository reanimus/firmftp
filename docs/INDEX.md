# Documentation

Current behavior is described here. Milestone IDs label historical evidence, not
application features or a current implementation plan. [AGENTS.md](../AGENTS.md)
guides agents through the codebase, maintenance workflow and ownership rules.

| Document | Purpose |
| --- | --- |
| [README](../README.md) | Product overview, setup and controls |
| [Release status](RELEASE.md) | Supported scope, evidence, remaining acceptance and upgrade |
| [Configuration](CONFIGURATION.md) | The single INI, defaults and validation |
| [FTP](FTP.md) | Commands, storage behavior and limits |
| [Storage timeouts](STORAGE-TIMEOUTS.md) | Measured latency, operation budgets and coordinated waits |
| [Logging](LOGGING.md) | Severity, scrolling, file rotation and failure behavior |
| [Message audit](LOG-MESSAGE-AUDIT.md) | Log templates and their levels |
| [Saved system networks](SYSTEM-NETWORKS.md) | Read-only NAND configuration fallback and selection |
| [Firmware preparation](FIRMWARE.md) | Read-only NAND loading and local SD firmware overrides |
| [Build/testing](TESTING.md) | Reproducible commands, support matrix and evidence index |
| [Dependencies](DEPENDENCIES.md) | Pinned submodules, generated subsets, local patches and offline source builds |
| [C/C++ coding style](CODING_STYLE.md) | Readability conventions, formatter scope and checks |
| [Architecture](ARCHITECTURE.md) | Ownership, memory, interfaces and recovery |
| [References](REFERENCES.md) | Pinned sources, licenses and source-review records |
| [Status](STATUS.md) | Current deployment, verified behavior and next investigation |
| [Maintenance](MAINTENANCE.md) | Prioritized correctness questions, review candidates and optional work |
| [Test request](../TEST_REQUEST.md) | Only the current operator handoff |

## Detailed implementation and historical evidence

[M1 SDIO](M1-SDIO.md), [M2 radio](M2-RADIO.md), [M3 network](M3-NETWORK.md), and
[the supplicant port](WPA-SUPPLICANT.md) retain register/protocol provenance and
experiments. Earlier pass/fail claims apply only to their named artifacts.
Current FTP and lifecycle behavior supersede the older M4–M6 descriptions.
The [native WEP ordering analysis](WEP-NATIVE-ORDER.md) records the distinction
between open-system and shared-key installation in the user's NWM module, the
failed experiments, target-statistics diagnostic and successful credential-lifetime
correction.

The [2026-10-20 status narrative](history/STATUS-2026-10-20.md) and
[2026-10-20 test narrative](history/TESTING-2026-10-20.md) preserve the review work
and recent feature experiments. Present-tense pending/deployment claims inside
archives are historical, not current instructions. Small M4/M5/M6 redirect pages
remain to keep older links working.

The pre-consolidation [status history](history/STATUS-2026-10-10.md),
[later implementation history](history/STATUS-2026-10-15-pre-release.md),
[test history](history/TESTING-2026-10-10.md),
[architecture history](history/ARCHITECTURE-2026-10-10.md), and
[source-review history](history/REFERENCES-2026-10-10.md) retain development detail.
Sanitized requests/results remain under [tests/hardware](../tests/hardware/).
Immutable `dist/` bundles retain their matching source, symbols and instructions.
