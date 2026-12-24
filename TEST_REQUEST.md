# Updater TLS, FTP append/hash and battery lock — HARDWARE_PENDING

Deployed by the operator and running. Nothing is tagged or published.

## Progress, 2026-12-23

| Step | Result |
| --- | --- |
| 1 | Running: the console's own `XSHA256` of the deployed payload matches the bundle, and its log file header names `firmftp-debug-1ea34910ff5f`. Model and Luma version not yet reported. |
| 2 | PASS: operator read `Secured with TLSv1.3 TLS1-3-CHACHA20-POLY1305-SHA256`. |
| 3 | PASS: eleven of eleven, `APPEND-HASH PASS`, test directory removed. |
| 4 | PASS at 2 MiB x 3: medians 172 KiB/s upload, 321 KiB/s server hash, 287 KiB/s download. See the note below. |
| 5 | PASS: a new directory is refused with 550 after **Protect files**. |
| 6 | Captured: `20261223-163256-000.png`, both battery switches visible. It also shows the Debug log and the unsaved-changes notice, so a cleaner capture may be preferred for the documentation. |
| 7 | Not attempted (optional). |
| 8 | Open: power off and a normal boot are not yet reported. |

Settings were saved once during the session (uptime 264 s), which turned on
file logging at Debug. The request asked for no save; the card's
`firmftp.ini` therefore differs from before the session until that is
reverted.

Step 4 note. The first attempt, at the default 8 MiB, failed in the client:
`tools/throughput_client.py` allowed 60 seconds for a whole upload instead of
60 seconds without progress. That is fixed in the working tree, uncommitted;
the firmware under test is unchanged. A 2 MiB profile taken between the two
attempts measured 34 KiB/s upload, 76 KiB/s server hash and 41 KiB/s download
on the same console, four to eight times slower than the passing run a few
minutes later. The cause is not known. The operator's Diagnostics snapshot
gives mean SD round trips of 3.5 ms per read and 4.9 ms per write over the
whole session, which match the fast rates; the slow state therefore adds its
time between storage requests, not inside them. It began before file logging
was enabled and the on-screen level was Debug in both states, so neither
explains it. A read-only run with the screens lit on the Connect tab was
fast (321 KiB/s hash, 290 KiB/s download), which rules out lit screens. The
operator moved the console between the slow and fast runs and suspects a
distant access point; not yet tested. The exit diagnostics show a single
association for the whole session, to the strongest access point seen at
connect (-37 dBm), and no signal sample after the first 15 seconds. Records
are in
`local/hardware-1ea34910ff5f/`.

Debug `firmftp-debug-1ea34910ff5f` from
`6ebc2c72ba13196dd3a1a378105b9a57c2e5fd0d` on branch
`updater-tls-and-data-safety`, clean tree.

- Build input SHA-256 `1ea34910ff5f11d007485cf9b6a46217151e4e79ea119e4ed3fa43468f66b536`
- Source patch SHA-256 `a0a507ecb603a216f8e3b3d036f9d436492bd557c8e2a8d0c3d8a64bf26c7363`
  (generated library sources only; no uncommitted edits)
- Bundle `dist/firmftp-debug-1ea34910ff5f.zip` SHA-256
  `c6f2fbb0d60cebac4b27b5734b9fbdb72716a3246dfdd916b607aee1b2cbded2`
- Payload `sd:/luma/payloads/firmftp-debug-1ea34910ff5f.firm`, 1950720 bytes
- Payload SHA-256 `9c04016af3d55b1cf301edbc412de930910e2e2bc8f0ea2c46c52ba8ff3732db`
- Status: HOST_TESTED (318 tests) / BUILD_VERIFIED; hardware pending.

## What this session settles

| # | Uncertainty | Evidence so far |
| --- | --- | --- |
| 1 | The updater negotiates TLS 1.3 on a console. Its ciphers, hashes and the patched record layer now run from the DSP region. | Host tests; three real release hosts from a host build |
| 2 | `APPE`, `HASH` and `XSHA256` on real SD storage | Host tests against the FTP core |
| 3 | Transfer rates, as a baseline for later tuning | None; measurement only, no pass threshold |
| 4 | The Files settings page with its two battery switches | Host-rendered image only |
| 5 | Optional: the MCU low-battery interrupt and the 5% write lock | Host tests of the policy only |

TLS 1.3 key updates and downgrade refusals stay host evidence: a console
cannot provoke either.

## Permitted writes

- The named payload, deployed beside the one in use. Keep the current payload.
- `firmftp-append-<id>` and `firmftp-bench-<id>` at the SD root. The two tools
  create them, write about 2 MiB and 8 MiB at a time, and remove only their own
  files and directory.
- One screenshot in `sd:/3ds/firmftp/screenshots/`.
- Configured file logs.

Do not choose **Install update** or **Download**, do not press **Save
settings**, and do not change the access point. No NAND, `boot.firm`,
bootloader or firmware changes. No deliberate power loss: see step 7.

## Steps

1. **Deploy and launch.** With the card mounted, run
   `python3 tools/prepare_sd.py --bundle dist/firmftp-debug-1ea34910ff5f --sd-root <mounted card> --reuse-config --keep-old`,
   or ask for an FTP deployment to the running console; use that too if the
   card has no `firmftp.ini`, which this helper requires. Power off through
   **Server → Power off**, launch the payload from Luma and confirm the build
   ID `firmftp-debug-1ea34910ff5f`. Wait for FTP to be ready and log in from
   an ordinary client. Note whether the log shows
   `Low-battery alarm unavailable; battery protection is limited`; it should
   not.
2. **Updater TLS.** In **Settings → Logs**, set the **On screen** level to
   **Debug**. It applies at once; leave without saving. Choose
   **Server → Check for updates**. If the clock is refused, use **Sync time**
   and check again.
   - Expect a result in the dialog: `You have the latest version.` while
     v1.4.0 is the newest release. If a newer one exists the dialog offers to
     install it; close the dialog instead.
   - Expect a log line `Secured with TLSv1.3 TLS1-3-CHACHA20-POLY1305-SHA256`,
     once per connection. Record each such line exactly as shown, including
     any that names TLS 1.2 or another cipher.
   - Set the **On screen** level back to its previous value.
3. **Append and hash.** Choose **Allow changes** on the console, then run
   `python3 local/hardware-1ea34910ff5f/append_hash_check.py`
   (add the port as an argument if it is not 21). It prompts for the address
   and login. Expect eleven `PASS` lines and `APPEND-HASH PASS`.
4. **Throughput baseline.** Run
   `python3 tools/throughput_client.py --report local/hardware-1ea34910ff5f/throughput-baseline.json --label "<model>, <upload mode>, boost <on/off>"`
   (add `--port` if needed). It uploads, server-hashes and downloads 8 MiB
   three times and verifies every transfer. Keep the console and access point
   where they normally are. A fresh report path is required for a rerun.
5. **Relock.** Choose **Protect files**.
6. **Screenshot.** Open **Settings → Files** so both battery switches show.
   Check that the top screen shows nothing private, press **HOME** once and
   wait for the notice. Fetch the new PNG over FTP into
   `local/hardware-1ea34910ff5f/`; it replaces
   `docs/screenshots/file-settings.png` afterwards.
7. **Battery lock, only if convenient.** This needs the battery to fall
   through 5% while firmftp runs unplugged with changes allowed.
   - Expect the warning
     `Battery low. File changes are locked until charging; active operations may finish`
     and the button to read **Charge to unlock**. Step 3's tool should then
     report that the console refused the test directory.
   - Connect the charger straight away. Expect
     `Battery lock released; choose Allow changes to resume` (or
     `…file changes are allowed` with write protection off).
   - Do not keep discharging toward 0% on purpose. If it happens anyway, the
     console should log `Battery critical. Closing files and powering off`
     and switch off by itself; report that if seen.
8. **Shut down.** **Server → Power off**, then confirm that a normal boot
   still works.

## Pass and report

Pass: steps 1–6 and 8 complete as described, and step 2 shows a `Secured
with TLSv1.3` line. Step 4 passes if it finishes; its rates are recorded, not
judged. Step 7 is reported separately when it is done.

Report the console model and Luma version, the build ID seen, each
`Secured with` line, the last lines of the step 3 output, the throughput
report path, and anything unexpected with its visible stage or message.
Credentials, network names and raw logs are not needed.

Stop and report instead of retrying if the update check ends with
`HTTPS verification failed; check clock` after a time sync, or with
`Update download was interrupted`, or if the console freezes or shows an
error screen. Use **Server → Power off** when it responds; never cut power
during a transfer.

## Rollback

Launch the previous payload from Luma; `--keep-old` leaves it in place.
Nothing else on the card changes. If a tool names a leftover test file or
directory, remove only that path.
