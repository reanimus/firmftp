# Historical snapshot — docs/M6-RELIABILITY.md

Archived before documentation consolidation. Statements describe earlier work;
use the [current documentation index](../INDEX.md) for current behavior.

# Persistent service (M6-PERSIST-001)

This revision supersedes the lifetime/retry limits in the historical notes below.
Normal FTP service has no overall timeout. Startup with an unavailable AP and
later link/IP loss share the same scan/association path; retries continue until
connection succeeds or B/START cancels. Waits are 1 s, 2 s, then 5 s, reset after
FTP becomes ready. They do not lengthen indefinitely and there is no retry count
or outage deadline. A completed scan with no AP is enough to retain validated
firmware/HTC/WMI for future scans, without requiring an initial successful join.

Each scan/association/EAPOL/key/DHCP attempt keeps its existing deadline. Absence,
association/authentication/DHCP timeouts, lost link/IP and failed authentication
return to scanning after clean owner teardown. No downgrade or credential bypass
is added. Known transport/credit/scan timeouts use full radio quiesce/bootstrap;
this fallback is repeatable with the same bounded wait. Invalid firmware or
protocol shapes, unsupported hardware, unsafe SD ownership and failed cleanup
stop visibly. The finite memory diagnostic retains its own test deadline.

Active FTP transfers now have no absolute 30-minute cutoff; the 60-second progress
timeout, passive accept expiry and idle control timeout remain. START still drains
owned filesystem work, synchronizes/closes the log, unmounts and powers off.
On reconnect, old sockets/listeners/IP/keys are discarded and writes relock.
Config and credentials are reloaded, with fresh device entropy for each attempt.

A fixed 16-entry recent-attempt ring replaces the fatal full-history limit. All
attempt summaries remain chronological events; separate 64-bit boot transfer
aggregates survive ring eviction. Network milliseconds accumulate sampled tick
deltas with fractional remainder, so hardware tick wrap cannot jump lwIP/FTP/WPA
timers backwards. Individual raw diagnostic counters may still wrap naturally;
they do not gate service lifetime. Attempt durations and boot totals are 64-bit.

HOST_TESTED: 100000 policy retries and attempt-history inserts, repeated transport
resets, startup absence followed by live rescan success, preserved command deadlines,
operator cancellation, nearly seven simulated days of actual FTP/lwIP/auth service
across raw-tick wraps, and progressing transfers beyond 30 minutes. The revised
hardware request checks normal startup/integrity and optional brief loss/recovery.
Startup absence and extended outages are deferred because prolonged disruption
of the operator network is not feasible. Long physical operation and the full M6 gate remain pending.

## Historical evidence and earlier designs

M6-004 is the passing live-radio AP-recovery build; M6-003 remains a full-rebootstrap rollback.
the full ten-cold-launch/30-minute mixed-transfer/recovery gate is pending.

## Receive ownership and throughput

SOURCE_REVIEWED: the original single-pbuf FTP receiver returns ERR_MEM when
another packet arrives while occupied. The pinned lwIP retries refused data on
incoming traffic or its 250 ms timer. A burst regression against actual lwIP and
delayed fake storage failed before the change: the second packet was still not
written after 100 ms. This establishes a host scheduling bug, not the proportion
of hardware time it explains. M5 hardware upload was 20.5 KiB/s; the new result
is 207.14 KiB/s in M6-003 (32 MiB), with 501.87 KiB/s download.

Each configured FTP session now has a fixed 4096-byte ring, equal to TCP_WND.
The receive callback copies the pbuf chain into the ring and frees the pbuf.
No filesystem calls, heap growth or receive-window credit occur in the callback.
The application consumes at most one 1024-byte chunk per session per tick.
Successful storage completion returns the corresponding TCP credit. Ring plus
in-flight bytes remain constrained by the receive window. Unexpected excess
input returns ERR_MEM; the application promptly retries refused input after
freeing capacity, using the pinned lwIP tcp_process_refused_data interface in
its single permitted application context. Abort/reset clears ring ownership;
FIN is delivered only after queued bytes have entered the upload state machine.

The fixed ring adds 128 KiB at the maximum 32 sessions to the checked 2 MiB FCRAM
arena. No TCP window, radio clock, security, file chunk size or completion-rule
change is included in this experiment. Log maximum per-session ring occupancy,
refusals/retries, completed write jobs and total observed write-job milliseconds.
The latter includes application scheduling latency, not only physical SD time.
Use this evidence to decide whether larger storage batches are useful next.
Client reports upload and download durations for the same file/build; each hash
is checked and the M5 32 MiB baseline is retained for comparison.

## Bounded reconnect (M6-004 candidate)

Recovery starts only after FTP has served. Link/IP loss closes old sessions and
listeners, drains the owned ARM9 job, removes only owned temporary files and
releases IP/auth allocations. Writes relock. The healthy HTC/WMI transport stays
alive, preserving endpoint and credit ownership. After waits of 1, 2, then at most
5 seconds, each retry reloads config/root and obtains fresh device entropy. It
sends disconnect and volatile key deletes, restores only firmware-allowed
channels, discards queued old data, scans and starts new WPA2/DHCP/FTP state.

Retries stop after a three-minute outage deadline or the boot's 16-rescan budget.
Success resets only the outage deadline. One full-rebootstrap fallback per boot
is allowed for transport/scan timeouts; parser, security, hardware and storage
faults stop. Initial unavailable AP/wrong password still stops. B/START remain
responsive. The live radio's one-hour service limit is not extended by rescans.
See ARCHITECTURE for ownership, key/packet disposal and attempt log semantics.

HOST_TESTED: repeated live rescans, missing AP, allowed channel restoration,
key-delete ordering, stale packet/scan-event disposal, unchanged upload/reset
counts, retained transport deadline, timeout/fatal/cancel handling; retry policy
caps, deadline wrap and cleanup prerequisites. Full native/FTP/IP regressions
remain required. These mocks cannot establish firmware behavior. M6-004 soft
recovery is HARDWARE_PASS on the documented target; M6-003 full-rebootstrap recovery also passed.

Historical implementation/results follow; earlier retry policies apply only to
their recorded artifacts.

## Naming and compatibility

Active FTP code uses ftp.h, ftp.c, ftp_config.c, ftp_lwip.c, ftp_storage.c and
Ftp/ftp_ symbols. The arena is .ftp_work at its unchanged address/budget. New
builds package firmftp.firm and deploy firmftp-debug-<source digest>.firm (or
release). Logs use firmftp-<source digest>-<index>.log. Milestones remain evidence
IDs and manifest metadata. Earlier hardware-layer milestone names remain for a
later mechanical cleanup; no archived artifact or evidence identity is rewritten.
The deployment verifier accepts legacy bundles and prunes only exact recognized
payload hashes, preserving local immutable rollback bundles.

## Operator tests and remaining gate

First run M6-001: ordinary upload checks plus paired timings, connection churn,
malformed command rejection and one AP-loss/recovery with post-recovery locking
and hashes. Keep this experiment to one cold launch before requesting a longer
reliability run. Follow the generated TEST_REQUEST for the built artifact.

The portable ftp_client.py uses explicit unique fixture destinations, hidden
credentials and sanitized failure reports. Optional --soak-seconds 1800 repeats
mixed reads/writes with hashes for at least 30 minutes (the final bounded transfer
may extend it). It creates at most 60 additional files of 512 KiB+17 bytes, with
at least 30 seconds per iteration. It never deletes or overwrites test/user files.
--recover keeps a disposable partial upload and old control connection open while
the operator interrupts/restores the AP, checks that the old session fails, checks
that no interrupted final file exists, verifies relocking, and repeats integrity.
With two APs, an outage that never breaks the link is not a recovery pass.

Full gate still requires ten cold launches, 30-minute mixed operation, resource
high-water accounting, repeat connect/disconnect and read/write integrity after
AP recovery on the documented console/AP. No universal compatibility, new security
mode, minimum throughput, power-loss atomicity or full-card integrity claim.

## M6-002 startup fixture removal

At the operator's request, m0-test.bin is no longer read or packaged. Successful
bounded config read/parsing and export-root lookup are the startup storage checks.
After radio/FTP stops, a successful export-root metadata lookup enables the
existing opt-in log-save path. Logs name these checks directly; no known-pattern
or end-to-end data integrity claim is attached to them. FTP client round trips
still provide checksum evidence. Deployment preserves legacy-bundle support:
old bundles restore the fixture they need; new manifests set startup_fixture=false.
The unused M0 parser/fixture host tests remain historical base coverage; they are
not a runtime requirement of the current payload.


## M6-003 recovery evidence and latency follow-up

M6-003 passes full-rebootstrap AP recovery after the workspace lifetime fix.
The first two retries failed AP discovery/association; the third returned to FTP
with writes locked and passed post-recovery transfer hashes. Backoffs accounted
for 105 scheduled seconds. The retained final wait is 60.001 seconds, followed by
13.438 seconds to FTP SERVING. Exact AP-off/AP-restored timestamps are unavailable.
Do not infer loss-detection latency from the total client elapsed time.

Ordinary-loss recovery should retain a healthy transport, clear connection keys,
IP and sessions, then scan/reassociate with shorter capped intervals and an overall
recovery deadline. Merely shrinking waits under a three-attempt limit reduces
opportunity for an AP reboot to finish. Full reset remains a transport fallback.
This softer path is planned, not implemented or proven by M6-003. Preserve the
passing artifact while implementing/host-testing explicit lifetime transitions.
Record attempt start/end/wait durations separately from the overwriting stage
ring, and avoid carrying prior FTP totals into failed pre-service attempt summaries.


M6-004 / HARDWARE_PASS: the live-radio path recovered with eight rescans and no
full restart. All client checks, direct SD hashes, write relock, old-session
rejection and post-recovery integrity passed; all attempt owners cleaned up.
See tests/hardware/M6-004.result.json. Timeout fallback/exhaustion remain untested
on hardware; this run does not complete the ten-launch/30-minute M6 gate.
