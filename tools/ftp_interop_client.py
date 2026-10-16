#!/usr/bin/env python3
"""Check FTP control compatibility in a unique disposable directory (local X unlock required)."""
import argparse
import ftplib
import getpass
import hashlib
import io
import json
import re
from pathlib import Path
import time
import uuid


def check(host, port, user, password, *, parent=None):
    if parent is not None and not re.fullmatch(r'/firmftp-reliability-[0-9a-f]{12}', parent):
        raise ValueError('Invalid test parent')
    report = {'test_id': 'FTP-INTEROP-001', 'result': 'FAIL', 'checks': {}}
    directory = 'firmftp-interop-' + uuid.uuid4().hex[:12]
    if parent is not None:
        directory = parent + '/' + directory
    report['directory'] = directory
    payload = bytes(range(256)) * 8192 + b'nonaligned-verify'
    tail = payload[:65537]
    stage = 'connect'
    started = time.monotonic()
    f = None

    def connect():
        ftp = ftplib.FTP()
        try:
            ftp.connect(host, port, timeout=60)
            ftp.login(user, password)
        except BaseException:
            ftp.close()
            raise
        return ftp

    def expect(reply, code):
        if not reply.startswith(code + ' '):
            raise RuntimeError('Unexpected reply code')

    def verify(ftp, name, expected):
        count = 0
        digest = hashlib.sha256()

        def receive(chunk):
            nonlocal count
            count += len(chunk)
            if count > len(expected):
                raise RuntimeError('Oversized readback')
            digest.update(chunk)

        expect(ftp.retrbinary('RETR ' + name, receive), '226')
        if count != len(expected) or digest.digest() != hashlib.sha256(expected).digest():
            raise RuntimeError('Readback mismatch')
        report.setdefault('files', []).append({'bytes': count, 'sha256': digest.hexdigest()})

    try:
        f = connect()
        stage = 'syntax and aliases'
        for cmd in ('TYPE l 8', 'MODE s', 'STRU f'):
            expect(f.sendcmd(cmd), '200')
        expect(f.sendcmd('ALLO 100 R 8'), '202')
        f.sock.sendall(b'NOOP\nXPWD\n')
        expect(f.getresp(), '200')
        expect(f.getresp(), '257')
        f.mkd(directory)
        f.cwd(directory)
        f.mkd(' leading space')
        expect(f.sendcmd('XCWD  leading space'), '250')
        if not f.pwd().endswith('/ leading space'):
            raise RuntimeError('Leading filename space lost')
        expect(f.sendcmd('XCUP'), '250')
        if f.pwd() != (directory if directory.startswith('/') else '/' + directory):
            raise RuntimeError('Alias changed directory unexpectedly')
        report['checks'][stage] = 'PASS'

        stage = 'literal LIST argument'
        f.mkd('-al')
        lines = []
        f.retrlines('LIST -al', lines.append)
        if lines:
            raise RuntimeError('Literal empty directory treated as LIST flags')
        report['checks'][stage] = 'PASS'

        stage = 'fixture upload'
        expect(f.storbinary('STOR fixture.bin', io.BytesIO(payload)), '226')
        report['checks'][stage] = 'PASS'

        stage = 'Telnet abort on same control connection'
        f.voidcmd('TYPE I')
        with f.transfercmd('RETR fixture.bin') as data:
            if not data.recv(1024):
                raise RuntimeError('No transfer data before abort')
            # Normal TCP bytes intentionally split around Telnet IP/DM; actual
            # TCP URG delivery is additionally covered by the raw-lwIP host test.
            for part in (b'\xff', b'\xf4\xff', b'\xf2AB', b'OR\r', b'\n'):
                f.sock.sendall(part)
            try:
                f.getresp()
            except ftplib.error_temp as exc:
                if str(exc)[:3] != '426':
                    raise
            else:
                raise RuntimeError('Missing aborted-transfer reply')
            expect(f.getresp(), '226')
        expect(f.sendcmd('NOOP'), '200')
        verify(f, 'fixture.bin', payload)
        report['checks'][stage] = 'PASS'

        stage = 'QUIT during upload'
        with f.transfercmd('STOR quit.bin') as data:
            f.putcmd('QUIT')
            data.sendall(tail)
        expect(f.getresp(), '226')
        expect(f.getresp(), '221')
        f.close()
        f = connect()
        f.cwd(directory)
        verify(f, 'quit.bin', tail)
        report['checks'][stage] = 'PASS'

        stage = 'cleanup'
        # Exact names created after our exclusive MKD succeeded; no recursion.
        f.delete('fixture.bin')
        f.delete('quit.bin')
        f.rmd('-al')
        f.rmd(' leading space')
        f.cwd('/')
        f.rmd(directory)
        f.quit()
        report['checks'][stage] = 'PASS'
        report['result'] = 'PASS'
    except Exception as exc:
        report['failed_stage'] = stage
        report['exception_type'] = type(exc).__name__
        if isinstance(exc, ftplib.Error) and str(exc)[:3].isdigit():
            report['reply_code'] = str(exc)[:3]
        report['recovery'] = 'Use START and retain the disposable directory for inspection.'
    finally:
        if f is not None:
            f.close()
    report['elapsed_seconds'] = round(time.monotonic() - started, 3)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, default=2121)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.port <= 65535:
        parser.error('Port must be 1..65535')
    if args.report.exists() or args.report.is_symlink():
        parser.error('Choose a fresh report path')
    host = input('Console IPv4 (not recorded): ').strip()
    user = input('FTP username: ')
    password = getpass.getpass('FTP password: ')
    input('Press X to unlock writes on the console, then Return: ')
    result = check(host, args.port, user, password)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    with args.report.open('x') as out:
        json.dump(result, out, indent=2)
        out.write('\n')
    print(result['result'] + '; report saved. Use START for safe shutdown.')
    return 0 if result['result'] == 'PASS' else 1


if __name__ == '__main__':
    raise SystemExit(main())
