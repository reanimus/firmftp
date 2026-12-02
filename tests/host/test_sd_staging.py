"""Exercise deployment publication and interruption on disposable host files."""
import errno
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

from build import ROOT
import prepare_sd as sd


class SdStagingTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='sd-staging-')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.target = self.root / 'firmftp-debug-test.firm'
        self.data = b'synthetic payload bytes' * 400

    def staging(self):
        return list(self.root.glob('.firmftp-copy-*.tmp'))

    def test_verify_sync_publish_and_repeat(self):
        rename = sd.rename_exclusive
        events = []

        def publish(source, target):
            self.assertFalse(target.exists())
            self.assertEqual(source.read_bytes(), self.data)
            events.append('publish')
            rename(source, target)

        sync = os.fsync
        def synced(descriptor):
            events.append('sync')
            return sync(descriptor)

        with mock.patch.object(sd, 'rename_exclusive', side_effect=publish), \
             mock.patch.object(sd.os, 'fsync', side_effect=synced):
            sd.install_file(self.target, self.data)
        self.assertLess(events.index('sync'), events.index('publish'))
        self.assertEqual(self.target.read_bytes(), self.data)
        self.assertEqual(self.staging(), [])
        with mock.patch.object(sd, 'rename_exclusive') as publish:
            sd.install_file(self.target, self.data)
            publish.assert_not_called()

    def test_existing_and_concurrent_files_are_never_replaced(self):
        self.target.write_bytes(b'user file')
        with self.assertRaises(ValueError):
            sd.install_file(self.target, self.data)
        self.assertEqual(self.target.read_bytes(), b'user file')
        self.target.unlink()
        rename = sd.rename_exclusive
        def arrival(source, target):
            target.write_bytes(b'concurrent file')
            rename(source, target)
        with mock.patch.object(sd, 'rename_exclusive', side_effect=arrival):
            with self.assertRaises(FileExistsError):
                sd.install_file(self.target, self.data)
        self.assertEqual(self.target.read_bytes(), b'concurrent file')
        self.assertEqual(self.staging(), [])

    def test_symlink_is_preserved_even_if_arriving_at_publication(self):
        outside = self.root / 'outside'
        outside.write_bytes(b'unrelated')
        self.target.symlink_to(outside)
        with self.assertRaises(ValueError):
            sd.install_file(self.target, self.data)
        self.target.unlink()
        rename = sd.rename_exclusive
        def arrival(source, target):
            target.symlink_to(outside)
            rename(source, target)
        with mock.patch.object(sd, 'rename_exclusive', side_effect=arrival):
            with self.assertRaises(FileExistsError):
                sd.install_file(self.target, self.data)
        self.assertTrue(self.target.is_symlink())
        self.assertEqual(outside.read_bytes(), b'unrelated')
        self.assertEqual(self.staging(), [])

    def test_short_write_sync_readback_and_rename_failures_allow_retry(self):
        fdopen = os.fdopen
        class ShortWriter:
            def __init__(self, descriptor, mode):
                self.stream = fdopen(descriptor, mode)
            def __enter__(self):
                return self
            def __exit__(self, *args):
                self.stream.close()
            def write(self, data):
                return self.stream.write(data[:3])

        faults = (
            mock.patch.object(sd.os, 'fdopen', side_effect=OSError(errno.ENOMEM, 'open stream')),
            mock.patch.object(sd.os, 'fdopen', side_effect=ShortWriter),
            mock.patch.object(sd.os, 'fsync', side_effect=OSError(errno.EIO, 'sync')),
            mock.patch.object(sd, 'same_file', return_value=False),
            mock.patch.object(sd, 'rename_exclusive', side_effect=OSError(errno.EIO, 'rename')),
        )
        for fault in faults:
            with fault, self.assertRaises((OSError, ValueError)):
                sd.install_file(self.target, self.data)
            self.assertFalse(self.target.exists())
            self.assertEqual(self.staging(), [])
            sd.install_file(self.target, self.data)
            self.assertEqual(self.target.read_bytes(), self.data)
            self.target.unlink()

    def test_directory_sync_failure_retains_complete_payload_for_retry(self):
        with mock.patch.object(sd, 'sync_directory', side_effect=OSError(errno.EIO, 'metadata')):
            with self.assertRaises(OSError):
                sd.install_file(self.target, self.data)
        self.assertEqual(self.target.read_bytes(), self.data)
        self.assertEqual(self.staging(), [])
        sd.install_file(self.target, self.data)

    def test_unsupported_exclusive_rename_fails_closed(self):
        with mock.patch.object(sd.sys, 'platform', 'unsupported'):
            with self.assertRaises(OSError) as raised:
                sd.install_file(self.target, self.data)
        self.assertEqual(raised.exception.errno, errno.ENOTSUP)
        self.assertFalse(self.target.exists())
        self.assertEqual(self.staging(), [])

    def test_directory_sync_unsupported_is_distinct_from_io_failure(self):
        for error in (errno.EINVAL, errno.ENOTSUP):
            with mock.patch.object(sd.os, 'fsync', side_effect=OSError(error, 'unsupported')):
                sd.sync_directory(self.root)
        with mock.patch.object(sd.os, 'fsync', side_effect=OSError(errno.EIO, 'failure')):
            with self.assertRaises(OSError):
                sd.sync_directory(self.root)

    def test_checked_fallback_requires_opt_in_and_unsupported_error(self):
        for error, enabled in ((errno.ENOTSUP, False), (errno.EIO, True),
                               (errno.EEXIST, True)):
            with mock.patch.object(sd, 'rename_exclusive', side_effect=OSError(error, 'injected')), \
                 mock.patch.object(sd, 'rename_checked') as fallback:
                with self.assertRaises(OSError):
                    sd.install_file(self.target, self.data, checked_rename=enabled)
                fallback.assert_not_called()
            self.assertFalse(self.target.exists())
        with mock.patch.object(sd, 'rename_exclusive', side_effect=OSError(errno.ENOTSUP, 'unsupported')):
            sd.install_file(self.target, self.data, checked_rename=True)
        self.assertEqual(self.target.read_bytes(), self.data)
        self.assertEqual((self.root / '.firmftp-deploy.lock').read_bytes(), b'')
        self.assertEqual(self.staging(), [])

    def test_checked_rename_preserves_arriving_destination_and_symlink(self):
        source = self.root / 'verified.tmp'
        source.write_bytes(self.data)
        self.target.write_bytes(b'concurrent')
        with self.assertRaises(FileExistsError):
            sd.rename_checked(source, self.target)
        self.assertEqual(self.target.read_bytes(), b'concurrent')
        self.target.unlink()
        self.target.symlink_to(self.root / 'missing')
        with self.assertRaises(FileExistsError):
            sd.rename_checked(source, self.target)
        self.assertTrue(self.target.is_symlink())
        self.assertEqual(source.read_bytes(), self.data)

    def test_checked_rename_refuses_busy_or_unrecognized_lock(self):
        import fcntl
        lock = self.root / '.firmftp-deploy.lock'
        source = self.root / 'verified.tmp'
        source.write_bytes(self.data)
        with lock.open('wb') as owner:
            fcntl.flock(owner, fcntl.LOCK_EX | fcntl.LOCK_NB)
            with self.assertRaises(BlockingIOError):
                sd.rename_checked(source, self.target)
        self.assertFalse(self.target.exists())
        lock.write_bytes(b'user data')
        with self.assertRaises(ValueError):
            sd.rename_checked(source, self.target)
        self.assertEqual(lock.read_bytes(), b'user data')
        lock.unlink()
        lock.symlink_to(source)
        with self.assertRaises(OSError):
            sd.rename_checked(source, self.target)
        self.assertEqual(source.read_bytes(), self.data)

    def test_checked_lock_releases_after_process_exit(self):
        lock = self.root / '.firmftp-deploy.lock'
        script = "import os,fcntl,sys; f=open(sys.argv[1],'wb'); fcntl.flock(f,fcntl.LOCK_EX); os._exit(73)"
        result = subprocess.run([sys.executable, '-c', script, str(lock)])
        self.assertEqual(result.returncode, 73)
        source = self.root / 'verified.tmp'
        source.write_bytes(self.data)
        sd.rename_checked(source, self.target)
        self.assertEqual(self.target.read_bytes(), self.data)

    def test_process_interruption_never_leaves_partial_final_name(self):
        # A child exits without finally blocks, once during writing and once
        # after verification. Neither leftover may block or be deleted by retry.
        script = '''
import os, sys
from pathlib import Path
import prepare_sd as sd
fdopen = os.fdopen
class InterruptedWriter:
    def __init__(self, descriptor, mode):
        self.stream = fdopen(descriptor, mode)
    def __enter__(self):
        return self
    def __exit__(self, *args):
        self.stream.close()
    def write(self, data):
        self.stream.write(data[:3])
        self.stream.flush()
        os.fsync(self.stream.fileno())
        os._exit(73)
if sys.argv[2] == 'write':
    sd.os.fdopen = InterruptedWriter
else:
    sd.rename_exclusive = lambda *args: os._exit(73)
sd.install_file(Path(sys.argv[1]), b'synthetic payload bytes' * 400)
'''
        for phase in ('write', 'publish'):
            before = set(self.staging())
            result = subprocess.run([sys.executable, '-c', script, str(self.target), phase],
                                    env=dict(os.environ, PYTHONPATH=str(ROOT / 'tools')))
            self.assertEqual(result.returncode, 73)
            self.assertFalse(self.target.exists())
            new = set(self.staging()) - before
            self.assertEqual(len(new), 1)
            leftover = new.pop()
            retained = leftover.read_bytes()
            self.assertEqual(retained, self.data[:3] if phase == 'write' else self.data)
            sd.install_file(self.target, self.data)
            self.assertEqual(self.target.read_bytes(), self.data)
            self.assertEqual(leftover.read_bytes(), retained)
            self.target.unlink()
