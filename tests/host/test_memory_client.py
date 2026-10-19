"""Independent hashlib client against the production C stream codec."""
import contextlib
import io
import json
import os
from pathlib import Path
import select
import subprocess
import tempfile
import unittest
from unittest import mock
import memory_client as client

ROOT = Path(__file__).resolve().parents[2]


class Pipe:
    def __init__(self):
        self.child = subprocess.Popen([str(ROOT/'build/host/stream-adapter')], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def sendall(self, data):
        self.child.stdin.write(data)
        self.child.stdin.flush()

    def recv(self, size):
        if not select.select([self.child.stdout], [], [], 3)[0]:
            raise TimeoutError('Adapter stalled')
        return os.read(self.child.stdout.fileno(), min(size, 7))

    def shutdown(self, _):
        self.child.stdin.close()

    def close(self):
        if self.child.poll() is None:
            self.child.kill()
        self.child.wait(timeout=3)
        for f in (self.child.stdin, self.child.stdout, self.child.stderr):
            f.close()


class ClientTests(unittest.TestCase):
    def test_actual_c_stream(self):
        pipe = Pipe()
        try:
            report = {}
            clock = iter(range(10000))
            client.run_stream(pipe, report, duration=100, clock=lambda: next(clock), progress=lambda _: None, minimum_ms=0)
            self.assertEqual(pipe.child.wait(timeout=3), 0, pipe.child.stderr.read())
            self.assertGreater(report['blocks'], 8)
            self.assertEqual(report['sha256_upload'], report['sha256_download'])
            self.assertEqual(report['tcp_result'], 'PASS')
            self.assertTrue(report['clean_eof'])
        finally:
            pipe.close()

    def test_corrupt_reply_fails(self):
        pipe = Pipe()
        original = pipe.recv
        count = [0]
        def corrupt(n):
            p = original(n)
            count[0] += len(p)
            return bytes([p[0] ^ 1]) + p[1:] if p and count[0] > 16 else p
        pipe.recv = corrupt
        try:
            with self.assertRaises(client.ProtocolError):
                client.run_stream(pipe, {}, duration=0, minimum_ms=0)
        finally:
            pipe.close()

    def test_untrusted_sizes_eof(self):
        sock = mock.Mock()
        sock.recv.return_value = b''
        with self.assertRaises(client.ProtocolError):
            client.exact(sock, 1)
        with self.assertRaises(client.ProtocolError):
            client.exact(sock, 4097)
        for value in ('bad', '::1', '0.0.0.0', '127.0.0.1', '224.0.0.1', '255.255.255.255'):
            with self.assertRaises(client.ProtocolError):
                client.address_input(value)
        self.assertEqual(client.address_input('192.0.2.42'), '192.0.2.42')

    def test_explicit_report_refuses_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'result.json'
            path.write_text('KEEP')
            with mock.patch('builtins.input') as prompt, contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(client.main(['--output', str(path), '--build-id', 'firmftp-debug-123456789abc']), 1)
                prompt.assert_not_called()
            self.assertEqual(path.read_text(), 'KEEP')

    def test_cancel_and_sanitized_os_error(self):
        for error in (KeyboardInterrupt(), OSError('private-address-or-data')):
            with tempfile.TemporaryDirectory() as tmp:
                path = Path(tmp)/'result.json'
                with mock.patch('builtins.input', side_effect=error), contextlib.redirect_stdout(io.StringIO()):
                    self.assertEqual(client.main(['--output', str(path), '--build-id', 'firmftp-debug-123456789abc']), 1)
                report = json.loads(path.read_text())
                self.assertEqual(report['result'], 'FAIL')
                self.assertNotIn('private-address-or-data', path.read_text())


if __name__ == '__main__':
    unittest.main()
