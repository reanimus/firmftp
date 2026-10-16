#!/usr/bin/env python3
"""Verify ASCII conversion in a new disposable directory; requires local X unlock."""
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


def fixtures():
    # Explicit wire/local pairs: do not reuse the server's conversion algorithm.
    # Repetition exceeds the TCP window and exercises shrinking receive credit.
    wire = b'x' * 1023 + b'\r\n' + b'line\r\n' * 6000
    local = b'x' * 1023 + b'\n' + b'line\n' * 6000
    wire += b'CR\r\0NUL\0UTF8:\xc3\xa9\xff\nraw\rX\r\r\nlast\r'
    local += b'CR\rNUL\0UTF8:\xc3\xa9\xff\nraw\rX\r\nlast\r'
    encoded = b'x' * 1023 + b'\r\n' + b'line\r\n' * 6000
    encoded += b'CR\r\0NUL\0UTF8:\xc3\xa9\xff\r\nraw\r\0X\r\0\r\nlast\r\0'
    return wire, local, encoded


def check(host, port, user, password, *, parent=None):
    if parent is not None and not re.fullmatch(r'/firmftp-reliability-[0-9a-f]{12}', parent):
        raise ValueError('Invalid test parent')
    report = {'test_id': 'FTP-ASCII-001', 'result': 'FAIL', 'checks': {}}
    directory = 'firmftp-ascii-' + uuid.uuid4().hex[:12]
    if parent is not None:
        directory = parent + '/' + directory
    report['directory'] = directory
    f = ftplib.FTP()
    stage = 'connect'
    started = time.monotonic()

    def require(condition):
        if not condition:
            raise RuntimeError('ASCII transfer mismatch')

    def retrieve(name, representation, expected):
        f.voidcmd('TYPE ' + representation)
        received = bytearray()
        with f.transfercmd('RETR ' + name) as data:
            while True:
                part = data.recv(8192)
                if not part:
                    break
                require(len(received) + len(part) <= len(expected))
                received.extend(part)
        require(f.voidresp().startswith('226') and received == expected)

    def refuse(command, code):
        try:
            f.sendcmd(command)
        except ftplib.error_perm as exc:
            require(str(exc).startswith(code + ' '))
        else:
            raise RuntimeError('Expected refusal was not returned')

    try:
        f.connect(host, port, timeout=60)
        f.login(user, password)
        f.mkd(directory)
        f.cwd(directory)
        wire, local, encoded = fixtures()
        stage = 'ASCII upload and binary readback'
        f.voidcmd('TYPE A N')
        with f.transfercmd('STOR text.txt') as data:
            # Split after CR near the disk chunk boundary; packet coalescing is
            # allowed. Exhaustive exact splits are independently host-tested.
            data.sendall(wire[:1024])
            for offset in range(1024, len(wire), 1023):
                data.sendall(wire[offset:offset + 1023])
        require(f.voidresp().startswith('226'))
        retrieve('text.txt', 'I', local)
        report['checks'][stage] = 'PASS'
        stage = 'ASCII download wire encoding'
        retrieve('text.txt', 'A', encoded)
        # Locally stored CRLF contains a literal CR under the LF convention.
        f.storbinary('STOR local-crlf.txt', io.BytesIO(b'a\r\nb\r'))
        retrieve('local-crlf.txt', 'A', b'a\r\0\r\nb\r\0')
        retrieve('local-crlf.txt', 'I', b'a\r\nb\r')
        report['checks'][stage] = 'PASS'
        stage = 'standard client text operations'
        f.storlines('STOR lines.txt', io.BytesIO(b'first\nsecond\r\nthird\n'))
        retrieve('lines.txt', 'I', b'first\nsecond\nthird\n')
        lines = []
        f.retrlines('RETR lines.txt', lines.append)
        require(lines == ['first', 'second', 'third'])
        report['checks'][stage] = 'PASS'
        stage = 'empty and unterminated text'
        for name, contents in [('empty.txt', b''), ('tail.txt', b'no newline')]:
            f.voidcmd('TYPE A')
            with f.transfercmd('STOR ' + name) as data:
                data.sendall(contents)
            require(f.voidresp().startswith('226'))
            retrieve(name, 'A', contents)
            retrieve(name, 'I', contents)
        report['checks'][stage] = 'PASS'
        stage = 'SIZE and restart representation rules'
        f.voidcmd('TYPE A')
        refuse('SIZE text.txt', '550')
        refuse('REST 1', '504')
        refuse('REST 0', '504')
        # The rejected restart must not poison later ASCII transfers.
        retrieve('text.txt', 'A', encoded)
        f.voidcmd('TYPE I')
        require(f.size('text.txt') == len(local))
        suffix = bytearray()
        def receive_suffix(part):
            require(len(suffix) + len(part) <= len(local) - 1024)
            suffix.extend(part)
        f.retrbinary('RETR text.txt', receive_suffix, rest=1024)
        require(suffix == local[1024:])
        # TYPE consumes a previously accepted binary restart token.
        f.sendcmd('REST 1024')
        retrieve('text.txt', 'A', encoded)
        report['checks'][stage] = 'PASS'
        stage = 'cleanup'
        for name in ('text.txt', 'local-crlf.txt', 'lines.txt', 'empty.txt', 'tail.txt'):
            f.delete(name)
        f.cwd('/')
        f.rmd(directory)
        f.quit()
        report['checks'][stage] = 'PASS'
        report['fixture'] = {
            'upload_wire_bytes': len(wire), 'local_bytes': len(local),
            'download_wire_bytes': len(encoded),
            'local_sha256': hashlib.sha256(local).hexdigest(),
            'download_wire_sha256': hashlib.sha256(encoded).hexdigest(),
        }
        report['result'] = 'PASS'
    except Exception as exc:
        report.update(failed_stage=stage, exception_type=type(exc).__name__)
        if isinstance(exc, ftplib.Error) and str(exc)[:3].isdigit():
            report['reply_code'] = str(exc)[:3]
        report['recovery'] = 'Use START and retain the disposable directory for inspection.'
    finally:
        f.close()
    report['elapsed_seconds'] = round(time.monotonic() - started, 3)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, default=2121)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or args.report.exists() or args.report.is_symlink():
        parser.error('Use a valid port and fresh report path')
    host = input('Console IPv4 (not recorded): ').strip()
    user = input('FTP username: ')
    password = getpass.getpass('FTP password: ')
    input('Press X to unlock writes, then Return: ')
    result = check(host, args.port, user, password)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    with args.report.open('x') as out:
        json.dump(result, out, indent=2)
        out.write('\n')
    print(result['result'] + '; report saved. Use START for safe shutdown.')
    return 0 if result['result'] == 'PASS' else 1


if __name__ == '__main__':
    raise SystemExit(main())
