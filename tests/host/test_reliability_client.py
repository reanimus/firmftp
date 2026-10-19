"""Reliability runner against the actual C FTP core, including restart/relock.

Process restart exercises the client recovery procedure, not native AP recovery.
"""
import contextlib
import ftplib
import io
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import Mock, patch
from build import ROOT
import reliability_client as client


class ReliabilityClient(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='reliability-', dir=ROOT / 'build/host'))
        (self.root / 'unrelated.bin').write_bytes(b'preserve me')
        self.server = None
        self.errors = (self.root / 'stderr').open('w+')
        self.addCleanup(self.errors.close)
        self.addCleanup(self.stop)

    def start(self, mode):
        self.server = subprocess.Popen([str(ROOT / 'build/host/ftp-posix'), str(self.root), '4', mode],
                                       stdout=subprocess.PIPE, stderr=self.errors, text=True)
        self.port = int(self.server.stdout.readline())

    def stop(self):
        if self.server is not None:
            self.server.terminate()
            code = self.server.wait(timeout=10)
            self.server.stdout.close()
            self.server = None
            self.assertEqual(code, 0)
        self.assertEqual((self.root / 'unrelated.bin').read_bytes(), b'preserve me')

    def run_check(self, mode, recovery):
        self.start(mode)
        original_connect = ftplib.FTP.connect
        ready = []
        def before_recovery():
            self.assertFalse(list(self.root.glob('firmftp-reliability-*/ap-interrupted.bin')))
            ready.append(True)
        # A new host adapter has a new ephemeral port. Redirect only this local
        # harness; hardware keeps the configured port and may change DHCP IP.
        def connect(ftp, host='', port=0, timeout=-999, source_address=None):
            return original_connect(ftp, '127.0.0.1', self.port, timeout, source_address)
        def recover():
            self.assertEqual(ready, [True])
            self.stop()
            self.start('locked')
            return None
        def unlock():
            self.stop()
            self.start(mode)
        checkpoints = []
        with patch.object(ftplib.FTP, 'connect', connect), contextlib.redirect_stdout(io.StringIO()):
            result = client.check('127.0.0.1', self.port, 'tester', 'test-only-password',
                                  seconds=0, workers=3, upload_mode='direct' if mode == 'direct' else 'staged',
                                  recover=recover if recovery else None, unlock=unlock,
                                  before_recovery=before_recovery,
                                  checkpoint=lambda r: checkpoints.append(json.loads(json.dumps(r))))
        self.assertEqual(result['result'], 'PASS', result)
        self.assertEqual(result['rounds'], 1)
        self.assertEqual(result['completed_jobs'], 5 if recovery else 3)
        self.assertFalse(result['thirty_minute_soak'])
        self.assertGreaterEqual(len(checkpoints), 3)
        directory = self.root / result['directory']
        self.assertEqual((directory / 'sentinel.bin').read_bytes(), client.SENTINEL)
        self.assertFalse(any(p.is_dir() for p in directory.iterdir()))
        if recovery:
            self.assertEqual(result['checks']['recovery write lock and retained data'], 'PASS')
            if mode == 'direct':
                self.assertEqual((directory / 'ap-interrupted.bin').read_bytes(), client.PARTIAL[:result['partial_upload_bytes']])
            else:
                self.assertFalse((directory / 'ap-interrupted.bin').exists())
        for secret in ('127.0.0.1', 'test-only-password'):
            self.assertNotIn(secret, json.dumps(result))

    def test_direct_mixed_and_restart_relock(self):
        self.run_check('direct', True)

    def test_staged_mixed_and_restart_relock(self):
        self.run_check('unlocked', True)

    def test_no_recovery_is_explicit(self):
        self.run_check('direct', False)

    def test_child_failure_retains_evidence_and_is_not_pass(self):
        self.start('direct')
        failure = {'result': 'FAIL', 'failed_stage': 'readback mismatch', 'directory': 'synthetic-child'}
        with patch.object(client, 'binary_check', return_value=failure):
            result = client.check('127.0.0.1', self.port, 'tester', 'test-only-password', seconds=0, workers=2)
        self.assertEqual(result['result'], 'FAIL')
        self.assertEqual(result['failed_job']['failed_stage'], 'readback mismatch')
        self.assertTrue((self.root / result['directory'] / 'sentinel.bin').is_file())

    def test_failure_privacy_and_bounds(self):
        with patch.object(ftplib.FTP, 'connect', side_effect=OSError('private address and password')):
            result = client.check('127.0.0.1', 1, 'tester', 'test-only-password', seconds=0)
        self.assertEqual(result['result'], 'FAIL')
        self.assertNotIn('private address', json.dumps(result))
        for options in ({'seconds': -1}, {'seconds': 1801}, {'workers': 1}, {'workers': 5}, {'upload_mode': 'unknown'}):
            with self.assertRaises(ValueError):
                client.check('127.0.0.1', 1, 'tester', 'test-only-password', **options)
        for check in (client.ascii_check, client.binary_check):
            with self.assertRaises(ValueError):
                check('127.0.0.1', 1, 'tester', 'test-only-password', parent='/../outside')

    def test_operator_must_observe_recovery(self):
        self.start('direct')
        def recover():
            raise RuntimeError('Not observed; private information must stay out')
        result = client.check('127.0.0.1', self.port, 'tester', 'test-only-password', seconds=0,
                              workers=2, recover=recover, unlock=lambda: None)
        self.assertEqual(result['result'], 'FAIL')
        self.assertEqual(result['failed_stage'], 'operator AP loss and recovery observation')
        self.assertNotIn('private information', json.dumps(result))

    def test_live_old_session_cannot_pass_recovery(self):
        self.start('direct')
        result = client.check('127.0.0.1', self.port, 'tester', 'test-only-password', seconds=0,
                              workers=2, recover=lambda: None, unlock=lambda: None)
        self.assertEqual(result['result'], 'FAIL')
        self.assertEqual(result['checks']['fresh FTP login after recovery'], 'PASS')
        self.assertEqual(result['failed_stage'], 'active old-control invalidation probe')

    def test_fresh_login_failure_is_distinct_from_stale_socket(self):
        self.start('direct')
        def recover():
            self.stop()
        result = client.check('127.0.0.1', self.port, 'tester', 'test-only-password', seconds=0,
                              workers=2, recover=recover, unlock=lambda: None)
        self.assertEqual(result['result'], 'FAIL')
        self.assertEqual(result['failed_stage'], 'fresh FTP login after recovery')


class OldControlProbe(unittest.TestCase):
    def test_lost_teardown_reset_only_after_outbound_probe(self):
        sock = Mock()
        def receive(size):
            if not sock.sendall.called:
                raise TimeoutError('Teardown packet lost during outage')
            self.assertEqual(sock.sendall.call_args.args, (b'NOOP\r\n',))
            raise ConnectionResetError()
        sock.recv.side_effect = receive
        client.probe_old_control(sock)
        sock.sendall.assert_called_once_with(b'NOOP\r\n')

    def test_eof_or_reset_is_required(self):
        for replies in ([b'426 Transfer aborted\r\n', b''], [ConnectionResetError()]):
            sock = Mock()
            sock.recv.side_effect = replies
            client.probe_old_control(sock)
        for replies in ([TimeoutError()], [b'426 Transfer aborted\r\n', TimeoutError()],
                        [b'200 NO', b'OP okay\r\n'], [b'x' * 512] * 8):
            sock = Mock()
            sock.recv.side_effect = replies
            with self.assertRaises((TimeoutError, RuntimeError)):
                client.probe_old_control(sock)

    def test_send_failures_are_not_all_treated_as_invalidation(self):
        for exc in (BrokenPipeError(), ConnectionResetError()):
            sock = Mock()
            sock.sendall.side_effect = exc
            client.probe_old_control(sock)
        for exc in (TimeoutError(), OSError('Network unreachable')):
            sock = Mock()
            sock.sendall.side_effect = exc
            with self.assertRaises(OSError):
                client.probe_old_control(sock)

    def test_total_probe_deadline(self):
        sock = Mock()
        sock.recv.return_value = b'x'
        with patch.object(client.time, 'monotonic', side_effect=[0, 1, 6]):
            with self.assertRaises(TimeoutError):
                client.probe_old_control(sock)
        self.assertEqual(sock.recv.call_count, 1)
