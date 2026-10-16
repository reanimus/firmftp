"""Capture lifecycle tests; no privileged commands or live network capture."""
from pathlib import Path
import signal
import stat
import subprocess
import tempfile
import unittest
from unittest.mock import Mock, patch
import ftp_capture as capture


class CaptureTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name).resolve()
        (self.root / 'local').mkdir()
        self.root_patch = patch.object(capture, 'ROOT', self.root)
        self.root_patch.start()
        self.dest = self.root / 'local' / 'trace'

    def tearDown(self):
        self.root_patch.stop()
        self.tmp.cleanup()

    def test_private_fresh_destination(self):
        path = capture.destination(self.dest)
        self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o700)
        with self.assertRaises(FileExistsError):
            capture.destination(path)
        with self.assertRaises(ValueError):
            capture.destination(self.root / 'elsewhere')
        with self.assertRaises(ValueError):
            capture.destination(self.root / 'local')
        (self.root / 'local' / 'alias').symlink_to(path, target_is_directory=True)
        with self.assertRaises(ValueError):
            capture.destination(self.root / 'local' / 'alias' / 'nested')

    @patch.object(capture.sys, 'platform', 'darwin')
    @patch.object(capture.subprocess, 'run')
    def test_route_and_no_shell_filter(self, run):
        run.return_value = Mock(stdout='route to: private\n  interface: en0\n')
        self.assertEqual(capture.interface_for('192.0.2.2'), 'en0')
        self.assertEqual(run.call_args.args[0], ['/sbin/route', '-n', 'get', '192.0.2.2'])
        run.side_effect = subprocess.CalledProcessError(1, 'route')
        with self.assertRaises(OSError):
            capture.interface_for('192.0.2.2')
        with self.assertRaises(ValueError):
            capture.Capture('192.0.2.2 or tcp', self.dest)

    @patch.object(capture.sys, 'platform', 'darwin')
    @patch.object(capture.os, 'geteuid', return_value=501)
    @patch.object(capture.subprocess, 'run')
    @patch.object(capture.subprocess, 'Popen')
    def test_ready_filter_rotation_and_exception_cleanup(self, popen, run, uid):
        process = Mock(returncode=0)
        process.poll.side_effect = [None, None, None, 0]
        def start(command, **kwargs):
            kwargs['stderr'].write(b'tcpdump: listening on en0, link-type EN10MB\n')
            kwargs['stderr'].flush()
            return process
        popen.side_effect = start
        with self.assertRaisesRegex(RuntimeError, 'client failure'):
            with capture.Capture('192.0.2.2', self.dest, 'en0'):
                raise RuntimeError('client failure')
        command = popen.call_args.args[0]
        self.assertEqual(command[-1], 'host 192.0.2.2 and tcp')
        self.assertIn('-Z', command)
        self.assertIn('--immediate-mode', command)
        self.assertIn('-U', command)
        self.assertEqual(command[command.index('-C') + 1], '64')
        self.assertEqual(command[command.index('-W') + 1], '2')
        self.assertEqual(popen.call_args.kwargs['umask'], 0o077)
        self.assertEqual(stat.S_IMODE((self.dest / 'tcpdump.log').stat().st_mode), 0o600)
        process.send_signal.assert_called_once_with(signal.SIGINT)
        process.wait.assert_called_once_with(timeout=5)

    def test_early_capture_exit_is_failure(self):
        c = capture.Capture('192.0.2.2', self.dest)
        c.process = Mock(returncode=1)
        c.process.poll.return_value = 1
        with self.assertRaises(OSError):
            c.__exit__(None, None, None)

    def test_stop_escalates_term_without_orphaning_sudo_monitor(self):
        c = capture.Capture('192.0.2.2', self.dest)
        c.process = Mock(returncode=0)
        c.process.poll.side_effect = [None, None, 0]
        c.process.wait.side_effect = [subprocess.TimeoutExpired('tcpdump', 5), 0]
        c.close()
        self.assertEqual([x.args[0] for x in c.process.send_signal.call_args_list],
                         [signal.SIGINT, signal.SIGTERM])

    @patch.object(capture.sys, 'platform', 'darwin')
    @patch.object(capture.os, 'geteuid', return_value=501)
    @patch.object(capture.subprocess, 'run')
    @patch.object(capture.subprocess, 'Popen')
    def test_startup_failure_prevents_client(self, popen, run, uid):
        process = Mock(returncode=1)
        process.poll.return_value = 1
        popen.return_value = process
        with self.assertRaises(OSError):
            with capture.Capture('192.0.2.2', self.dest, 'en0'):
                self.fail('Client must not start')
        self.assertTrue(popen.call_args.kwargs['stderr'].closed)

    def test_client_saves_report_before_capture_shutdown_failure(self):
        import contextlib
        import io
        import json
        import ftp_client
        report = self.root / 'result.json'
        class FailureAtExit:
            def __enter__(self):
                return self
            def __exit__(self, *args):
                self.saved = json.loads(report.read_text())
                raise OSError('capture failed')
        recorder = FailureAtExit()
        args = ['ftp_client.py', 'run', '--readback-only', '--manifest', 'unused',
                '--report', str(report), '--capture', str(self.dest)]
        with patch.object(ftp_client.sys, 'argv', args), \
             patch.object(ftp_client.sys.stdin, 'isatty', return_value=True), \
             patch.object(ftp_client, 'read_manifest', return_value={}), \
             patch.object(ftp_client.getpass, 'getpass', side_effect=['192.0.2.2', 'private', 'secret']), \
             patch.object(ftp_client, 'check', return_value={'result': 'PASS'}) as check, \
             patch.object(capture, 'Capture', return_value=recorder), \
             contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()), \
             self.assertRaises(SystemExit) as error:
            ftp_client.main()
        self.assertEqual(error.exception.code, 1)
        self.assertEqual(recorder.saved, {'result': 'PASS'})
        self.assertTrue(check.call_args.kwargs['readback_only'])
        self.assertNotIn('secret', report.read_text())
