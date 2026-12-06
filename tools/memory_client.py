#!/usr/bin/env python3
"""Checksummed trusted-LAN memory test. No FTP, credentials, remote files or SD writes."""
import argparse
import hashlib
import ipaddress
import json
import platform
from pathlib import Path
import re
import shutil
import socket
import struct
import subprocess
import sys
import time

PORT = 50003
HEADER = struct.Struct('<8sII32s')
MAX_BYTES = 1024 * 1024 * 1024
MAX_BLOCKS = 262144


class ProtocolError(ValueError):
    """Only fixed public diagnostic strings, never received packet contents."""


def exact(sock, size):
    if not 0 <= size <= 4096:
        raise ProtocolError('RECEIVE_SIZE')
    data = bytearray()
    deadline = time.monotonic() + 20
    while len(data) < size:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError('Receive deadline')
        if hasattr(sock, 'settimeout'):
            sock.settimeout(remaining)
        part = sock.recv(size - len(data))
        if not part:
            raise ProtocolError('EARLY_EOF')
        data.extend(part)
    return bytes(data)


def pattern(sequence, size):
    return bytes(((i * 73 + 19) ^ (sequence * 29) ^ (i >> 8)) & 255 for i in range(size))


def run_stream(sock, report, duration=601.0, clock=time.monotonic, progress=print, minimum_ms=600000):
    magic, block_max, minimum = struct.unpack('<8sII', exact(sock, 16))
    if magic != b'FFM3RDY1' or block_max != 4096 or minimum != minimum_ms:
        raise ProtocolError('GREETING')
    if duration * 1000 < minimum:
        raise ProtocolError('DURATION_TOO_SHORT')
    report.update(server_minimum_ms=minimum, blocks=0, bytes_each_direction=0, tcp_result='RUNNING')
    up, down = hashlib.sha256(), hashlib.sha256()
    start = last = clock()
    sequence = 0
    # Include nonaligned blocks without sacrificing sustained traffic.
    sizes = (4096, 4096, 4096, 4096, 513, 4096, 4096, 1)
    while sequence == 0 or clock() - start < duration:
        size = sizes[sequence % len(sizes)]
        if sequence >= MAX_BLOCKS or report['bytes_each_direction'] + size > MAX_BYTES:
            raise ProtocolError('STREAM_LIMIT')
        data = pattern(sequence, size)
        digest = hashlib.sha256(data).digest()
        if hasattr(sock, 'settimeout'):
            sock.settimeout(20)
        sock.sendall(HEADER.pack(b'FFM3BLK1', sequence, size, digest) + data)
        magic, number, length, received_hash = HEADER.unpack(exact(sock, HEADER.size))
        if (magic, number, length) != (b'FFM3ACK1', sequence, size):
            raise ProtocolError('BLOCK_HEADER')
        echo = exact(sock, size)
        if received_hash != digest or hashlib.sha256(echo).digest() != digest or echo != data:
            raise ProtocolError('BLOCK_HASH')
        up.update(data)
        down.update(echo)
        sequence += 1
        report.update(blocks=sequence, bytes_each_direction=report['bytes_each_direction'] + size)
        elapsed = clock() - start
        report['stream_seconds'] = round(elapsed, 3)
        if clock() - last >= 30:
            progress(f"{int(elapsed)}s: {sequence} checked blocks, {report['bytes_each_direction']} bytes each way")
            last = clock()
    digest = up.digest()
    if digest != down.digest():
        raise ProtocolError('AGGREGATE_HASH')
    sock.sendall(HEADER.pack(b'FFM3END1', sequence, report['bytes_each_direction'], digest))
    final = exact(sock, HEADER.size)
    if final != HEADER.pack(b'FFM3DONE', sequence, report['bytes_each_direction'], digest):
        raise ProtocolError('FINAL_HASH')
    sock.shutdown(socket.SHUT_WR)
    if hasattr(sock, 'settimeout'):
        sock.settimeout(20)
    if sock.recv(1):
        raise ProtocolError('TRAILING_DATA')
    elapsed = clock() - start
    report.update(stream_seconds=round(elapsed, 3), sha256_upload=up.hexdigest(), sha256_download=down.hexdigest(),
                  server_final_sha256=digest.hex(), clean_eof=True, tcp_result='PASS',
                  bytes_per_second_each_direction=round(report['bytes_each_direction'] / max(elapsed, 0.001), 1))


def ping(address):
    program = shutil.which('ping')
    if not program:
        return 'UNAVAILABLE'
    system = platform.system()
    if system == 'Darwin':
        args = ['-n', '-c', '3', '-W', '1000', address]
    elif system == 'Linux':
        args = ['-n', '-c', '3', '-W', '1', address]
    elif system == 'Windows':
        args = ['-n', '3', '-w', '1000', address]
    else:
        return 'UNSUPPORTED_HOST'
    try:
        result = subprocess.run([program, *args], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=10)
        return 'PASS' if result.returncode == 0 else 'FAIL'
    except (OSError, subprocess.TimeoutExpired):
        return 'ERROR'


def address_input(value):
    try:
        address = ipaddress.IPv4Address(value)
    except ipaddress.AddressValueError:
        raise ProtocolError('Use the numeric IPv4 address on the console screen') from None
    if address.is_unspecified or address.is_multicast or address.is_loopback or int(address) == 0xffffffff:
        raise ProtocolError('Use a unicast console IPv4 address')
    return str(address)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True, type=Path, help='Explicit new JSON result file; refuses overwrite')
    parser.add_argument('--build-id', required=True, help='Displayed firmftp-debug-<12 hex digits> build ID')
    args = parser.parse_args(argv)
    if not re.fullmatch(r'(?:firmftp|m3)-(debug|release)-[0-9a-f]{12}', args.build_id):
        parser.error('Invalid build ID')
    report = dict(test_id='MEMORY-001', build_id=args.build_id, evidence='HARDWARE_PENDING', result='FAIL',
                  capture='Operator client; reconcile with matching console log before hardware classification',
                  client_os=platform.system(), client_os_version=platform.release(), python=platform.python_version(),
                  protocol='FFM3-v1', tcp_result='NOT_RUN', icmp_result='NOT_RUN')
    # Reserve only the explicitly named new destination before any network work.
    try:
        output = args.output.open('x', encoding='utf-8')
    except OSError:
        print('Cannot create result file (must be new, with an existing parent directory).', file=sys.stderr)
        return 1
    with output:
        try:
            print('Wait for TCP CLIENT WAIT on the console. This tests memory for about 10 minutes.')
            address = address_input(input('Console IPv4 address (kept out of the report): ').strip())
            report['icmp_result'] = ping(address)
            print('ICMP:', report['icmp_result'])
            with socket.create_connection((address, PORT), timeout=15) as sock:
                sock.settimeout(20)
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                run_stream(sock, report)
            report['result'] = 'PASS' if report['icmp_result'] == 'PASS' else 'PARTIAL'
        except KeyboardInterrupt:
            report['error'] = 'CANCELLED'
        except ProtocolError as e:
            report['error'] = str(e)
        except (OSError, EOFError) as e:
            # OS socket errors can embed private addresses; export only the type.
            report['error'] = type(e).__name__
        if report['tcp_result'] == 'RUNNING':
            report['tcp_result'] = 'FAIL'
        json.dump(report, output, indent=2)
        output.write('\n')
    print(report['result'] + ': ' + ('checksummed TCP transfer complete' if report['tcp_result'] == 'PASS' else report.get('error', 'TCP failed')))
    print('Result saved. Logging is automatic when enabled; choose Server > Power off for safe shutdown.')
    return 0 if report['result'] == 'PASS' else 1


if __name__ == '__main__':
    sys.exit(main())
