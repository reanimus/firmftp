#!/usr/bin/env python3
"""Check literal listings in a unique disposable directory; requires local X unlock."""
import argparse
import ftplib
import getpass
import hashlib
import io
import json
from pathlib import Path
import re
import time
import uuid


def check(host, port, user, password):
    report = {'test_id': 'FTP-LISTING-001', 'result': 'FAIL', 'checks': {}}
    directory = 'firmftp-listing-' + uuid.uuid4().hex[:12]
    report['directory'] = directory
    payload = bytes(range(256)) * 16 + b'listing integrity'
    name = 'file café 日本語.bin'
    stage = 'connect'
    started = time.monotonic()
    f = ftplib.FTP()

    def listing(command):
        rows = []
        f.retrlines(command, rows.append)
        return rows

    def require(condition):
        if not condition:
            raise RuntimeError('Listing mismatch')

    try:
        f.connect(host, port, timeout=60)
        f.login(user, password)
        stage = 'fixture upload'
        f.mkd(directory)
        f.cwd(directory)
        f.mkd('folder with spaces')
        f.mkd('-al')
        f.storbinary('STOR ' + name, io.BytesIO(payload))
        report['checks'][stage] = 'PASS'
        stage = 'single file LIST and NLST'
        rows = listing('LIST ' + name)
        require(len(rows) == 1 and rows[0].startswith('-rw-rw-rw- '))
        require(rows[0].endswith(' ' + name) and int(rows[0].split()[4]) == len(payload))
        require(listing('NLST ' + name) == [name])
        report['initial_date_form'] = 'recent' if re.search(r'\d\d:\d\d ' + re.escape(name) + '$', rows[0]) else 'year_or_unknown'
        report['checks'][stage] = 'PASS'
        stage = 'directory permissions and literal paths'
        rows = listing('LIST')
        require(any(row.startswith('drwxrwxrwx ') and row.endswith(' folder with spaces') for row in rows))
        require(listing('LIST folder with spaces') == [] and listing('LIST -al') == [])
        report['checks'][stage] = 'PASS'
        stage = 'old timestamp and machine metadata'
        require(f.sendcmd('MFMT 20010102120000 ' + name).startswith('213 '))
        rows = listing('LIST ' + name)
        require(len(rows) == 1 and re.search(r'Jan +[123]  2001 ' + re.escape(name) + '$', rows[0]))
        facts = dict(f.mlsd())
        require(facts[name]['modify'] == '20010102120000' and int(facts[name]['size']) == len(payload))
        report['checks'][stage] = 'PASS'
        stage = 'missing target and MLSD file rejection'
        for command in ('LIST missing.bin', 'MLSD ' + name):
            try:
                listing(command)
            except ftplib.error_perm as exc:
                require(str(exc).startswith('550 '))
            else:
                raise RuntimeError('Missing target unexpectedly accepted')
            require(f.voidcmd('NOOP').startswith('200 '))
        require(listing('NLST -al') == [])
        report['checks'][stage] = 'PASS'
        stage = 'readback and cleanup'
        received = bytearray()
        def receive(chunk):
            require(len(received) + len(chunk) <= len(payload))
            received.extend(chunk)
        f.retrbinary('RETR ' + name, receive)
        require(received == payload)
        report['file'] = {'bytes': len(received), 'sha256': hashlib.sha256(received).hexdigest()}
        f.delete(name)
        f.rmd('folder with spaces')
        f.rmd('-al')
        f.cwd('/')
        f.rmd(directory)
        f.quit()
        report['checks'][stage] = 'PASS'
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
