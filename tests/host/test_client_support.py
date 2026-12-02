"""Exercise report ownership and the real client entry points without a console."""
import contextlib
import getpass
import importlib
import io
import json
from pathlib import Path
import stat
import tempfile
import unittest
from unittest.mock import patch
import warnings

import client_support as support


CLIENTS = ('file_management', 'compatibility', 'compatibility_extras',
           'upload_resume', 'ftp_listing', 'ftp_ascii', 'ftp_interop',
           'ftp', 'ftp_read', 'reliability')


class ClientSupportTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.report = self.root / 'result.json'

    def test_exclusive_private_report_and_shorter_checkpoint(self):
        with support.report_file(self.report) as output:
            self.assertEqual(stat.S_IMODE(self.report.stat().st_mode), 0o600)
            support.save_report(output, {'result': 'RUNNING', 'checks': ['long'] * 100})
            with self.assertRaises(FileExistsError):
                with support.report_file(self.report):
                    self.fail('Second writer accepted')
            support.save_report(output, {'result': 'PASS'})
        self.assertTrue(output.closed)
        self.assertEqual(json.loads(self.report.read_text()), {'result': 'PASS'})

    def test_symlinks_and_missing_parent(self):
        self.report.symlink_to(self.root / 'missing')
        with self.assertRaises(ValueError):
            with support.report_file(self.report):
                self.fail('Dangling symlink accepted')
        self.report.unlink()
        link = self.root / 'link'
        link.symlink_to(self.root, target_is_directory=True)
        with self.assertRaises(ValueError):
            with support.report_file(link / 'new.json'):
                self.fail('Symlink parent accepted')
        with self.assertRaises(FileNotFoundError):
            with support.report_file(self.root / 'missing/new.json', create_parents=False):
                self.fail('Missing parent accepted')
        self.assertFalse((self.root / 'missing').exists())

    def test_interrupt_and_sync_failure_keep_owned_evidence(self):
        with self.assertRaises(KeyboardInterrupt):
            with support.report_file(self.report) as output:
                support.save_report(output, {'result': 'RUNNING'})
                raise KeyboardInterrupt
        self.assertTrue(output.closed)
        self.assertEqual(json.loads(self.report.read_text())['result'], 'RUNNING')
        with support.report_file(self.root / 'sync.json') as output:
            with patch.object(support.os, 'fsync', side_effect=OSError('private detail')):
                with self.assertRaises(OSError):
                    support.save_report(output, {'result': 'FAIL'})

    def test_private_input_refuses_redirect_and_echo_fallback(self):
        with patch('sys.stdin.isatty', return_value=False), patch('getpass.getpass') as prompt:
            with self.assertRaises(ValueError):
                support.prompt_credentials()
            prompt.assert_not_called()
        def fallback(prompt):
            warnings.warn('Cannot disable echo', getpass.GetPassWarning)
            self.fail('Echo fallback continued')
        with patch('sys.stdin.isatty', return_value=True), patch('getpass.getpass', side_effect=fallback):
            with self.assertRaises(getpass.GetPassWarning):
                support.prompt_credentials()

    def test_credentials_and_safe_cli_failure(self):
        with patch('sys.stdin.isatty', return_value=True), \
             patch('getpass.getpass', side_effect=['192.0.2.1', 'user', 'password']):
            self.assertEqual(support.prompt_credentials(), ('192.0.2.1', 'user', 'password'))
        for values in (['bad private address'], ['192.0.2.1', 'bad:user', 'secret'],
                       ['192.0.2.1', 'user', 'bad\r\nPASS secret']):
            error = io.StringIO()
            with patch('sys.stdin.isatty', return_value=True), \
                 patch('getpass.getpass', side_effect=values), contextlib.redirect_stderr(error):
                self.assertEqual(support.run_cli(support.prompt_credentials), 1)
            self.assertNotIn('secret', error.getvalue())
            self.assertNotIn('private address', error.getvalue())

    def invoke(self, name, *, existing=False, sync_failure=False):
        client = importlib.import_module(name + '_client')
        destination = self.root / (name + '.json')
        if existing:
            destination.write_text('previous evidence')
        args = [name, '--report', str(destination)]
        if name == 'ftp':
            args.insert(1, 'run')
        if name in ('ftp', 'ftp_read'):
            args += ['--manifest', 'unused']
        if name == 'reliability':
            args += ['--build-id', 'firmftp-release-123456789abc', '--seconds', '0']
        function = 'run' if name == 'upload_resume' else 'check'
        def check(*args, **kwargs):
            self.assertTrue(destination.is_file(), 'Report not reserved before network work')
            self.assertEqual(destination.read_bytes(), b'')
            result = {'result': 'PASS'}
            if name == 'reliability':
                kwargs['checkpoint'](result)
            return result
        with contextlib.ExitStack() as stack:
            stack.enter_context(patch('sys.argv', args))
            stack.enter_context(patch('builtins.input', return_value=''))
            prompt = stack.enter_context(patch.object(client, 'prompt_credentials',
                                                      return_value=('192.0.2.1', 'user', 'secret')))
            network = stack.enter_context(patch.object(client, function, side_effect=check))
            if name in ('ftp', 'ftp_read'):
                stack.enter_context(patch.object(client, 'read_manifest', return_value={}))
            if sync_failure:
                stack.enter_context(patch.object(support.os, 'fsync', side_effect=OSError('private failure')))
            output, errors = io.StringIO(), io.StringIO()
            stack.enter_context(contextlib.redirect_stdout(output))
            stack.enter_context(contextlib.redirect_stderr(errors))
            try:
                result = support.run_cli(client.main)
            except SystemExit as error:
                result = error.code
            if existing:
                prompt.assert_not_called()
                network.assert_not_called()
        return result, destination, output.getvalue(), errors.getvalue()

    def test_every_client_reserves_report_before_network_and_preserves_existing(self):
        for name in CLIENTS:
            with self.subTest(client=name):
                result, path, _, _ = self.invoke(name)
                self.assertIn(result, (0, None))
                self.assertEqual(json.loads(path.read_text())['result'], 'PASS')
                self.assertNotIn('secret', path.read_text())
                result, path, _, _ = self.invoke(name, existing=True)
                self.assertNotIn(result, (0, None))
                self.assertEqual(path.read_text(), 'previous evidence')

    def test_every_client_fails_if_report_sync_fails(self):
        for name in CLIENTS:
            with self.subTest(client=name):
                result, _, output, errors = self.invoke(name, sync_failure=True)
                self.assertNotIn(result, (0, None))
                self.assertNotIn('PASS', output)
                self.assertNotIn('private failure', errors)
