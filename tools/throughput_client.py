#!/usr/bin/env python3
"""Measure FTP upload, download and server-side hash rates on a console.

Use this to record a baseline before changing TCP windows, FTP chunk sizes or
the SD path, then repeat it with identical parameters afterwards. Rates are
observations of one client, network and card; they are not a guarantee.

The default workflow uploads deterministic data into a unique directory,
asks the server to hash it, downloads it again and deletes only its own
files. Every transfer is verified with SHA-256. `--remote-file` instead reads
one existing file and writes nothing. Address and credentials are prompted
for locally and never stored in the report.
"""
import argparse
import concurrent.futures
import ftplib
import hashlib
import platform
import re
import statistics
import time
import uuid
from pathlib import Path
from client_support import prompt_credentials, report_file, save_report, run_cli

TEST_ID = 'FTP-THROUGHPUT-001'
MIN_BYTES = 64 * 1024
MAX_BYTES = 64 * 1024 * 1024
# Bounds the SD space one round can occupy; this is not a fill test.
MAX_ROUND_BYTES = 128 * 1024 * 1024
MAX_STREAMS = 4
MAX_ROUNDS = 10
# A transfer slower than this is reported as a failure instead of waiting
# indefinitely. Generous: the purpose is measurement, not a pass threshold.
FLOOR_BYTES_PER_SECOND = 8 * 1024
SOCKET_TIMEOUT_SECONDS = 60
SEND_STEP_BYTES = 64 * 1024
PHASES = ('upload', 'hash', 'download')
REMOTE_FILE_PATTERN = r'/(?:[A-Za-z0-9 _.()+-]+/)*[A-Za-z0-9 _.()+-]+'


class MeasurementFailed(Exception):
    """A transfer finished with the wrong size or digest."""


def payload(stream, size):
    """Deterministic, incompressible bytes; distinct for each stream."""
    return hashlib.shake_256(b'firmftp-throughput-%d' % stream).digest(size)


def deadline_seconds(size):
    return SOCKET_TIMEOUT_SECONDS + size / FLOOR_BYTES_PER_SECOND


def send_all(channel, data):
    """Send every byte, timing out on lack of progress instead of in total.

    socket.sendall() applies the socket timeout to the whole call, which would
    require any upload to finish within SOCKET_TIMEOUT_SECONDS. Sending in
    steps makes that timeout mean "no progress"; the floor rate bounds the
    whole transfer.
    """
    channel.settimeout(SOCKET_TIMEOUT_SECONDS)
    limit = time.monotonic() + deadline_seconds(len(data))
    view = memoryview(data)
    sent = 0
    while sent < len(view):
        sent += channel.send(view[sent:sent + SEND_STEP_BYTES])
        if time.monotonic() > limit:
            raise MeasurementFailed('Upload deadline')


def rate(size, seconds):
    """Whole bytes per second; a zero-length interval reports no rate."""
    return int(size / seconds) if seconds > 0 else 0


def summarize(samples):
    """Minimum, median and maximum of bytes-per-second samples."""
    if not samples:
        return None
    return {'samples': len(samples), 'min_bytes_per_second': min(samples),
            'median_bytes_per_second': int(statistics.median(samples)),
            'max_bytes_per_second': max(samples)}


def validate(size, rounds, streams, mode, remote_file):
    if mode not in ('both', 'upload', 'download'):
        raise ValueError('Invalid mode')
    if not 1 <= rounds <= MAX_ROUNDS:
        raise ValueError('Rounds must be 1..%d' % MAX_ROUNDS)
    if not 1 <= streams <= MAX_STREAMS:
        raise ValueError('Streams must be 1..%d' % MAX_STREAMS)
    if remote_file is not None:
        if mode != 'download':
            raise ValueError('--remote-file is read-only; use --mode download')
        if not re.fullmatch(REMOTE_FILE_PATTERN, remote_file) or \
                any(part in ('.', '..') for part in remote_file.split('/')):
            raise ValueError('Invalid remote file path')
        return
    if not MIN_BYTES <= size <= MAX_BYTES or size * streams > MAX_ROUND_BYTES:
        raise ValueError('Size must be %d..%d bytes and at most %d per round'
                         % (MIN_BYTES, MAX_BYTES, MAX_ROUND_BYTES))


def run(host, port, user, password, *, size=8 * 1024 * 1024, rounds=3,
        streams=1, mode='both', remote_file=None, label=''):
    """Return a report without the address, credentials or server text."""
    validate(size, rounds, streams, mode, remote_file)
    if len(label) > 200 or any(ord(char) < 32 or ord(char) > 126 for char in label):
        raise ValueError('Label must be at most 200 printable ASCII characters')
    report = {'test_id': TEST_ID, 'result': 'FAIL', 'label': label,
              'parameters': {'bytes': size, 'rounds': rounds, 'streams': streams,
                             'mode': mode, 'existing_file': remote_file is not None},
              'client': {'python': platform.python_version(),
                         'system': platform.system()},
              'rounds': [], 'summary': {}}
    started = time.monotonic()
    stage = 'connect'
    directory = None
    owned = set()

    def connect():
        control = ftplib.FTP()
        control.connect(host, port, timeout=SOCKET_TIMEOUT_SECONDS)
        try:
            control.login(user, password)
            control.voidcmd('TYPE I')
        except BaseException:
            control.close()
            raise
        return control

    def upload(stream, path, data):
        with connect() as control:
            begun = time.monotonic()
            with control.transfercmd('STOR ' + path) as channel:
                owned.add(path)
                send_all(channel, data)
            sent = time.monotonic()
            # The final reply follows the server's sync, close and publication.
            control.sock.settimeout(deadline_seconds(len(data)))
            if not control.voidresp().startswith('226'):
                raise MeasurementFailed('Upload was not completed')
            committed = time.monotonic()
            control.quit()
        return {'stream': stream, 'bytes': len(data),
                'sent_seconds': round(sent - begun, 3),
                'seconds': round(committed - begun, 3),
                'bytes_per_second': rate(len(data), committed - begun)}

    def server_hash(stream, path, expected):
        with connect() as control:
            control.sock.settimeout(deadline_seconds(expected['bytes']))
            begun = time.monotonic()
            reply = control.sendcmd('XSHA256 ' + path)
            seconds = time.monotonic() - begun
            control.quit()
        if reply.split()[-1].lower() != expected['sha256']:
            raise MeasurementFailed('Server hash mismatch')
        return {'stream': stream, 'bytes': expected['bytes'],
                'seconds': round(seconds, 3),
                'bytes_per_second': rate(expected['bytes'], seconds)}

    def download(stream, path, expected):
        digest = hashlib.sha256()
        count = 0
        first = None
        limit = deadline_seconds(expected['bytes']) if expected else None
        with connect() as control:
            begun = time.monotonic()
            with control.transfercmd('RETR ' + path) as channel:
                channel.settimeout(SOCKET_TIMEOUT_SECONDS)
                while True:
                    block = channel.recv(65536)
                    if not block:
                        break
                    if first is None:
                        first = time.monotonic()
                    count += len(block)
                    digest.update(block)
                    if limit is not None and time.monotonic() - begun > limit:
                        raise MeasurementFailed('Download deadline')
            if not control.voidresp().startswith('226'):
                raise MeasurementFailed('Download was not completed')
            finished = time.monotonic()
            control.quit()
        if expected and (count != expected['bytes'] or
                         digest.hexdigest() != expected['sha256']):
            raise MeasurementFailed('Download integrity mismatch')
        return {'stream': stream, 'bytes': count, 'sha256': digest.hexdigest(),
                'first_byte_seconds': round((first or finished) - begun, 3),
                'seconds': round(finished - begun, 3),
                'bytes_per_second': rate(count, finished - begun)}

    def parallel(function, arguments):
        """Run one phase on every stream; return results and aggregate rate."""
        begun = time.monotonic()
        with concurrent.futures.ThreadPoolExecutor(max_workers=streams) as pool:
            results = list(pool.map(lambda item: function(*item), arguments))
        seconds = time.monotonic() - begun
        total = sum(item['bytes'] for item in results)
        return {'streams': results, 'seconds': round(seconds, 3),
                'bytes_per_second': rate(total, seconds)}

    samples = {phase: [] for phase in PHASES}
    try:
        with connect() as control:
            stage = 'features'
            features = [line.strip() for line in control.sendcmd('FEAT').splitlines()[1:-1]]
            report['server_hash'] = 'XSHA256' in features
            if remote_file is None:
                stage = 'create directory'
                directory = 'firmftp-bench-' + uuid.uuid4().hex[:12]
                control.mkd('/' + directory)
                report['directory'] = directory
            control.quit()
        contents = None
        if remote_file is None:
            contents = [payload(stream, size) for stream in range(streams)]
        expected = None if contents is None else [
            {'bytes': len(data), 'sha256': hashlib.sha256(data).hexdigest()}
            for data in contents]
        for index in range(rounds):
            entry = {'round': index + 1}
            report['rounds'].append(entry)
            if remote_file is None:
                paths = ['/%s/round%d-stream%d.bin' % (directory, index + 1, stream)
                         for stream in range(streams)]
                stage = 'upload'
                entry['upload'] = parallel(
                    upload, [(stream, paths[stream], contents[stream])
                             for stream in range(streams)])
                samples['upload'].append(entry['upload']['bytes_per_second'])
            else:
                paths = [remote_file] * streams
                if expected is None:
                    # The first read defines the content every later read and
                    # the server's own hash must reproduce.
                    stage = 'reference download'
                    reference = download(0, remote_file, None)
                    expected = [{'bytes': reference['bytes'],
                                 'sha256': reference['sha256']}] * streams
                    report['parameters']['bytes'] = reference['bytes']
            if report['server_hash']:
                stage = 'server hash'
                entry['hash'] = parallel(
                    server_hash, [(stream, paths[stream], expected[stream])
                                  for stream in range(streams)])
                samples['hash'].append(entry['hash']['bytes_per_second'])
            if mode != 'upload':
                stage = 'download'
                entry['download'] = parallel(
                    download, [(stream, paths[stream], expected[stream])
                               for stream in range(streams)])
                for item in entry['download']['streams']:
                    del item['sha256']
                samples['download'].append(entry['download']['bytes_per_second'])
            if remote_file is None:
                stage = 'delete'
                with connect() as control:
                    for path in paths:
                        control.delete(path)
                        owned.discard(path)
                    control.quit()
        if directory is not None:
            stage = 'remove directory'
            with connect() as control:
                control.rmd('/' + directory)
                control.quit()
            directory = None
        report['result'] = 'PASS'
    except Exception as exc:  # Report the stage, never the server's text.
        report['failed_stage'] = stage
        report['exception_type'] = type(exc).__name__
    if directory is not None:
        # Best effort: remove only names this run created. Leftovers are named
        # (they contain no private data) so the operator can delete them.
        try:
            with connect() as control:
                for path in sorted(owned):
                    try:
                        control.delete(path)
                        owned.discard(path)
                    except ftplib.all_errors:
                        pass
                control.rmd('/' + directory)
                control.quit()
            directory = None
        except ftplib.all_errors:
            pass
    report['cleanup'] = 'complete' if directory is None else 'incomplete'
    if directory is not None:
        report['leftover_directory'] = directory
    report['summary'] = {phase: summarize(samples[phase]) for phase in PHASES
                         if samples[phase]}
    report['elapsed_seconds'] = round(time.monotonic() - started, 3)
    return report


def describe(report):
    """Human-readable medians for the terminal; the report keeps every sample."""
    lines = []
    for phase in PHASES:
        summary = report['summary'].get(phase)
        if summary:
            lines.append('%-8s median %8.1f KiB/s  (min %.1f, max %.1f, %d round%s)' % (
                phase, summary['median_bytes_per_second'] / 1024,
                summary['min_bytes_per_second'] / 1024,
                summary['max_bytes_per_second'] / 1024, summary['samples'],
                '' if summary['samples'] == 1 else 's'))
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--port', type=int, default=21)
    parser.add_argument('--report', type=Path, required=True,
                        help='fresh JSON report path, for example under local/')
    parser.add_argument('--mib', type=float, default=8.0,
                        help='size of each generated file in MiB (default 8)')
    parser.add_argument('--rounds', type=int, default=3)
    parser.add_argument('--streams', type=int, default=1,
                        help='parallel connections per phase (default 1)')
    parser.add_argument('--mode', choices=('both', 'upload', 'download'), default='both')
    parser.add_argument('--remote-file',
                        help='read this existing absolute path instead of uploading; '
                             'requires --mode download and writes nothing')
    parser.add_argument('--label', default='',
                        help='free text stored in the report, such as the upload mode, '
                             'boost setting or change being compared')
    arguments = parser.parse_args()
    if not 1 <= arguments.port <= 65535:
        parser.error('Port must be 1..65535')
    if arguments.report.exists():
        parser.error('Choose a fresh report destination')
    size = int(arguments.mib * 1024 * 1024)
    try:
        validate(size, arguments.rounds, arguments.streams, arguments.mode,
                 arguments.remote_file)
    except ValueError as error:
        parser.error(str(error))
    with report_file(arguments.report) as output:
        host, user, password = prompt_credentials()
        if arguments.remote_file is None:
            input('Select Allow changes on the Connect tab (unless protection is '
                  'off), then Return: ')
        report = run(host, arguments.port, user, password, size=size,
                     rounds=arguments.rounds, streams=arguments.streams,
                     mode=arguments.mode, remote_file=arguments.remote_file,
                     label=arguments.label)
        save_report(output, report)
    print(describe(report))
    print(report['result'] + '; report saved.')
    if report['cleanup'] != 'complete':
        print('Cleanup incomplete: remove /' + report['leftover_directory'] +
              ' on the console when convenient.')
    return 0 if report['result'] == 'PASS' else 1


if __name__ == '__main__':
    raise SystemExit(run_cli(main))
