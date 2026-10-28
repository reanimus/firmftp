# Filesystem response budgets

Whole-file chain operations have a **600,000 ms (ten-minute)** ARM11/PXI response
budget. Other requests retain five seconds. This is a practical allowance for a
trusted-LAN homebrew server, not a universal FAT32 or SD worst-case guarantee.
SD/TMIO command deadlines, IPC FIFO deadlines and panic cleanup are unchanged.

`include/ipc_timeout.h` selects the longer budget for `FOPEN` (which may truncate),
`FLSEEK`, `FUNLINK`, typed `FREMOVE`, `FREPLACE`, `FUPLOAD_OPEN` (truncate/resume),
`FTRUNCATE`, and `FGETFREE` (which may scan the FAT). Selection matches complete
command encodings. Ordinary reads, writes, sync/close, metadata queries, NAND
loader requests and entropy requests keep their existing short deadline.
This does not promise that every possible directory lookup or allocation scan
fits the short deadline; those extreme cases have not been measured.

## Sizing rationale

A deliberately scattered 1 GiB file with 32 KiB clusters took **54.776 seconds**
to delete on a spare SD card. This motivates headroom for slow storage, but is
not a comparison between card models or a universal worst case.

The actual FatFs adapter on that exact image counted **98,312 sector read/write
calls plus one sync**. Each transfer was 512 bytes. The measured interval includes
CPU, sync and IPC work, so dividing it by the call count is an effective average,
not an isolated SD-command latency:

```text
54.776 s / 98,312 calls = 0.000557165 s/call
ceil((2^32 - 1) / 32,768) = 131,072 clusters for a maximum-size file
3 * 131,072 + 8 = 393,224 calls in the same-layout deletion model
393,224 * 0.000557165 s = 219.091 s (3 min 39 s)
600 s / 219.091 s = 2.74 times the extrapolated duration
```

The factor of three is one FAT-sector read and two mirrored FAT-sector writes
per cluster when successive links always miss the single FAT window. Eight calls
are the observed directory/FSInfo overhead for this fixture, not an absolute bound
for arbitrary paths. Nearby/contiguous cluster links are much cheaper.

The [Microsoft FAT specification, pp. 9 and 34](https://www.cs.fsu.edu/~cop4610t/assignments/project3/spec/fatspec.pdf)
allows one sector per cluster and limits file length to 4,294,967,295 bytes.
At our supported 512-byte sector size, that permits 8,388,608 file clusters and
about 25.17 million FAT reads/writes for the chain alone. Scaling this deliberately
extreme combination gives about 3 h 54 min. The user explicitly chose not to size
the server for that theoretical case. The ten-minute setting does not reject
smaller-cluster volumes, but pathological files on them may still time out.

No operation count bounds arbitrary SD stalls, repeated operations over a file's
lifetime, corrupted allocation chains or all path/allocation-search overhead.
The selected limit is a workload-informed policy with headroom.

## Coordination and failure behavior

- FTP pauses its five-minute control-idle and sixty-second transfer-inactivity
  clocks while its storage job is outstanding, including the tick collecting
  completion. A command blocked behind another FTP/logger storage owner receives
  the same allowance. Actual filesystem latency statistics still include the wait.
- Idle clients and transfers waiting only for network acknowledgments retain
  normal deadlines. The fifteen-second passive connection deadline is unchanged.
  Client-side timeouts remain outside the server's control.
- Disconnect, ABOR and local stop retain accepted jobs/buffers until completion;
  an accepted filesystem mutation cannot be canceled halfway through safely.
  START can therefore wait for outstanding storage to finish.
- Logger rotation deletion gets the same ten-minute allowance. Its pause/flush
  paths do not impose an earlier deadline on that deletion. Ordinary logger
  operations still have five seconds; the ordinary thirty-second flush budget
  excludes time spent awaiting rotation deletion.
- If the file-log FIFO stays full for five seconds, file logging fails visibly
  instead of panicking or blocking the application for ten minutes. Any pending
  job retains its buffers until drained; screen logging continues.

The native 32-bit tick subtraction is unchanged: 600 seconds fits comfortably
inside both timer periods, including a deadline that crosses counter wrap.
There is no new progress protocol or FatFs algorithm customization.

Host regressions cover command selection, tick arithmetic, delayed deletion and
transfer, shared-owner backpressure, resumed network deadlines, disconnect/drain,
and the rotation timeout boundary. Ordinary-card checks cover upload/download,
resume, file management, shutdown and normal boot. They do not validate a
ten-minute hardware operation or every pathological filesystem layout.
