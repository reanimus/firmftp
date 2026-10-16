#!/usr/bin/env python3
"""Bounded mixed FTP soak and operator-assisted AP recovery in one new directory.

Reuses the actual ASCII and cancellation/integrity clients concurrently. Child
checks remove only their own exact files on success; failures retain evidence.
The parent and small recovery fixtures remain for SD readback. Reports omit
addresses, credentials and raw exception/reply text. No console control or AP
automation is assumed. A short host run is not a native 30-minute pass.
"""
import argparse
import concurrent.futures
import ftplib
import getpass
import hashlib
import io
import ipaddress
import json
import os
from pathlib import Path
import re
import sys
import time
import uuid
import warnings
from ftp_ascii_client import check as ascii_check
from ftp_interop_client import check as binary_check

SENTINEL = bytes(range(256)) * 4 + b'unchanged'
PARTIAL = bytes(range(256)) * 256


def probe_old_control(sock):
    """Challenge a stale tuple after fresh login proves the service is reachable.

    Teardown while Wi-Fi is down need not deliver FIN/RST to this host. Sending
    NOOP lets the recovered TCP stack reject the old tuple. Passive recv alone
    can time out even after correct server teardown. Timeout remains inconclusive
    (and fails the check), including when the old DHCP address is unreachable.
    """
    deadline = time.monotonic() + 5
    received = b''
    try:
        sock.settimeout(5)
        sock.sendall(b'NOOP\r\n')
        while len(received) < 4096:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError('Old control invalidation unverified')
            sock.settimeout(remaining)
            part = sock.recv(min(512, 4096 - len(received)))
            if not part:
                return
            received += part
            # Outstanding transfer replies (e.g. 426) alone are not proof of
            # invalidation. An accepted NOOP positively identifies a live session.
            if any(line.startswith(b'200 ') for line in received.split(b'\r\n')[:-1]):
                raise RuntimeError('Old control connection accepted NOOP')
    except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError):
        return
    raise RuntimeError('Old control connection did not close within reply limit')


def check(host, port, user, password, *, seconds=1800, workers=3,
          upload_mode='direct', recover=None, unlock=None, checkpoint=None, before_recovery=None):
    if not 0 <= seconds <= 1800 or not 2 <= workers <= 4 or upload_mode not in ('direct', 'staged'):
        raise ValueError('Invalid test bounds')
    report = {'test_id': 'RELIABILITY-002', 'result': 'FAIL', 'checks': {},
              'directory': 'firmftp-reliability-' + uuid.uuid4().hex[:12],
              'requested_seconds': seconds, 'workers': workers, 'upload_mode': upload_mode,
              'rounds': 0, 'completed_jobs': 0, 'binary_jobs': 0, 'ascii_jobs': 0,
              'recent_jobs': [], 'retained_files': ['sentinel.bin']}
    parent = '/' + report['directory']
    stage = 'create disposable directory'
    started = time.monotonic()

    def save():
        report['elapsed_seconds'] = round(time.monotonic() - started, 3)
        if checkpoint:
            checkpoint(report)

    def connect():
        f = ftplib.FTP()
        try:
            f.connect(host, port, timeout=30)
            f.login(user, password)
            return f
        except BaseException:
            f.close()
            raise

    def expect(reply, code):
        if not reply.startswith(code + ' '):
            raise RuntimeError('Unexpected reply code')

    def verify(f, name, expected):
        digest = hashlib.sha256()
        count = 0
        def receive(part):
            nonlocal count
            count += len(part)
            if count > len(expected):
                raise RuntimeError('Oversized readback')
            digest.update(part)
        expect(f.retrbinary('RETR ' + parent + '/' + name, receive), '226')
        if count != len(expected) or digest.digest() != hashlib.sha256(expected).digest():
            raise RuntimeError('Readback mismatch')

    def job(kind):
        result = (binary_check if kind == 'binary' else ascii_check)(host, port, user, password, parent=parent)
        return {'kind': kind, **result}

    def record(result):
        report['recent_jobs'].append(result)
        del report['recent_jobs'][:-32]
        if result['result'] != 'PASS':
            report['failed_job'] = result
            raise RuntimeError('Child check failed')
        report['completed_jobs'] += 1
        report[result['kind'] + '_jobs'] += 1

    try:
        with connect() as f:
            f.mkd(parent)  # Exclusive creation; never adopt a pre-existing folder.
            expect(f.storbinary('STOR ' + parent + '/sentinel.bin', io.BytesIO(SENTINEL)), '226')
            verify(f, 'sentinel.bin', SENTINEL)
            f.quit()
        report['checks'][stage] = 'PASS'
        save()
        stage = 'concurrent mixed soak'
        began = last_progress = time.monotonic()
        # Complete at least one round for focused host tests. Three workers use
        # at most three simultaneous sessions; no background control connection.
        with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
            while not report['rounds'] or time.monotonic() - began < seconds:
                kinds = ['binary' if (i + report['rounds']) % 2 == 0 else 'ascii' for i in range(workers)]
                futures = [pool.submit(job, kind) for kind in kinds]
                results = [future.result() for future in futures]
                # Save all peers' results even if one failed; do not lose the
                # failing child directory when another future finishes first.
                failed = None
                for result in results:
                    try:
                        record(result)
                    except RuntimeError as exc:
                        failed = exc
                if failed:
                    raise failed
                report['rounds'] += 1
                report['soak_seconds'] = round(time.monotonic() - began, 3)
                save()
                if time.monotonic() - last_progress >= 30:
                    print(f"{report['soak_seconds']:.0f}s: {report['completed_jobs']} checked jobs; "
                          f"{report['binary_jobs']} binary, {report['ascii_jobs']} ASCII", flush=True)
                    last_progress = time.monotonic()
        report['checks'][stage] = 'PASS'
        report['thirty_minute_soak'] = report['soak_seconds'] >= 1800

        if recover is not None:
            if unlock is None:
                raise ValueError('Recovery requires local unlock callback')
            stage = 'operator AP loss and recovery observation'
            save()  # Preserve completed soak evidence before operator interaction.
            if before_recovery:
                before_recovery()  # Wait for the operator before opening a timed upload.
            old = connect()
            try:
                old.voidcmd('TYPE I')
                with old.transfercmd('STOR ' + parent + '/ap-interrupted.bin') as data:
                    data.sendall(PARTIAL)
                    replacement = recover()
                    previous_host = host
                    if replacement:
                        host = str(ipaddress.IPv4Address(replacement))
                    report['recovery_address_changed'] = host != previous_host
                    report['checks'][stage] = 'PASS'
                    stage = 'fresh FTP login after recovery'
                    with connect() as fresh:
                        fresh.quit()
                    report['checks'][stage] = 'PASS'
                    save()
                    stage = 'active old-control invalidation probe'
                    probe_old_control(old.sock)
            finally:
                old.close()
            report['checks'][stage] = 'PASS'
            stage = 'recovery write lock and retained data'
            with connect() as f:
                try:
                    f.storbinary('STOR ' + parent + '/locked-probe.bin', io.BytesIO(b'probe'))
                except ftplib.error_perm as exc:
                    if str(exc)[:3] != '550':
                        raise
                else:
                    raise RuntimeError('Recovery writes were not relocked')
                verify(f, 'sentinel.bin', SENTINEL)
                f.voidcmd('TYPE I')
                try:
                    size = f.size(parent + '/ap-interrupted.bin')
                except ftplib.error_perm as exc:
                    if upload_mode != 'staged' or str(exc)[:3] != '550':
                        raise
                else:
                    if upload_mode != 'direct' or size is None or not 0 <= size <= len(PARTIAL):
                        raise RuntimeError('Unexpected interrupted upload')
                    verify(f, 'ap-interrupted.bin', PARTIAL[:size])
                    report['partial_upload_bytes'] = size
                    report['retained_files'].append('ap-interrupted.bin')
                f.quit()
            report['checks'][stage] = 'PASS'
            save()
            unlock()
            stage = 'post-recovery integrity'
            for kind in ('binary', 'ascii'):
                record(job(kind))
            report['checks'][stage] = 'PASS'
        else:
            report['recovery'] = 'NOT_RUN'
        stage = 'final sentinel integrity'
        with connect() as f:
            verify(f, 'sentinel.bin', SENTINEL)
            f.quit()
        report['checks'][stage] = 'PASS'
        report['sentinel_sha256'] = hashlib.sha256(SENTINEL).hexdigest()
        report['result'] = 'PASS'
    except (Exception, KeyboardInterrupt) as exc:
        report['failed_stage'] = stage
        report['exception_type'] = type(exc).__name__
        if isinstance(exc, ftplib.Error) and str(exc)[:3].isdigit():
            report['reply_code'] = str(exc)[:3]
        report['recovery_instruction'] = 'Use START; retain the disposable directory and report.'
    finally:
        save()
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, default=2121)
    parser.add_argument('--seconds', type=int, default=1800, help='0..1800; default 30 minutes')
    parser.add_argument('--workers', type=int, default=3, help='2..4; server must allow this many sessions')
    parser.add_argument('--upload-mode', choices=('direct', 'staged'), default='direct')
    parser.add_argument('--recover', action='store_true', help='Prompt for a brief AP restart after the soak')
    parser.add_argument('--build-id', required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or not 0 <= args.seconds <= 1800 or not 2 <= args.workers <= 4:
        parser.error('Invalid port, duration or worker count')
    if not re.fullmatch(r'firmftp-(debug|release)-[0-9a-f]{12}', args.build_id):
        parser.error('Supply the expected displayed build ID')
    if args.report.exists() or args.report.is_symlink() or any(p.is_symlink() for p in args.report.parents):
        parser.error('Choose a fresh report path without symlinks')
    if not sys.stdin.isatty():
        parser.error('Run interactively in a local terminal')
    with warnings.catch_warnings():
        warnings.simplefilter('error', getpass.GetPassWarning)
        host = str(ipaddress.IPv4Address(getpass.getpass('Console IPv4 (hidden): ')))
        user = getpass.getpass('FTP username (hidden): ')
        password = getpass.getpass('FTP password (hidden): ')
    input('Check displayed build ' + args.build_id + '. Close other FTP clients, press X to unlock, then Return: ')
    def recover():
        print('Partial upload is open. Briefly restart the serving AP now. Keep the console powered on.', flush=True)
        observed = input('After seeing network loss/seeking and then FTP ready / locked, type yes (no prolonged outage): ')
        if observed.strip().lower() != 'yes':
            raise RuntimeError('Network loss and recovery not confirmed')
        return getpass.getpass('Current console IPv4 (hidden; blank if unchanged): ').strip()
    def unlock():
        input('Recovery lock check passed. Press X again; confirm writes unlocked, then Return: ')
    def before_recovery():
        input('Mixed soak finished. Return when ready to restart the AP promptly; no transfer is open yet: ')
    args.report.parent.mkdir(parents=True, exist_ok=True)
    with args.report.open('x') as out:
        def checkpoint(report):
            report['expected_build_id'] = args.build_id
            out.seek(0)
            json.dump(report, out, indent=2)
            out.write('\n')
            out.truncate()
            out.flush()
            os.fsync(out.fileno())
        result = check(host, args.port, user, password, seconds=args.seconds, workers=args.workers,
                       upload_mode=args.upload_mode, recover=recover if args.recover else None,
                       unlock=unlock, checkpoint=checkpoint, before_recovery=before_recovery)
    print(result['result'] + '; report saved. Use START for safe shutdown; retain the test directory.')
    return 0 if result['result'] == 'PASS' else 1


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, getpass.GetPassWarning, EOFError, KeyboardInterrupt):
        raise SystemExit('Client setup/report I/O interrupted or failed; no private details printed. Use START safely.')
