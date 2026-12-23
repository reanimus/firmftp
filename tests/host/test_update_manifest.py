"""Release tag/schema identity and checked publication."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import update_manifest
import update_ca

# A past date keeps these fixtures valid whenever the suite runs.
DATE = '#define FIRMFTP_RELEASE_DATE "2026-01-02"\n'


class ManifestTests(unittest.TestCase):
    def test_checked_release(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'include').mkdir()
            (root / 'include/release_version.h').write_text('#define FIRMFTP_VERSION "1.2.3"\n' + DATE)
            build = root / 'build/release'
            build.mkdir(parents=True)
            firm = build / 'firmftp.firm'
            firm.write_bytes(b'FIRM' + bytes(508))
            digest = hashlib.sha256(firm.read_bytes()).hexdigest()
            (build / 'verified.json').write_text(json.dumps({'artifacts': {'firmftp.firm': digest}, 'input_hashes': {'include/release_version.h': hashlib.sha256((root / 'include/release_version.h').read_bytes()).hexdigest()}}))
            output = root / 'update.json'
            with mock.patch.object(update_manifest, 'verify') as verify:
                value = update_manifest.generate(root, 'v1.2.3', output)
                verify.assert_called_once_with(firm, build, require_timezone=True)
                self.assertEqual(value, {'schema': 1, 'version': '1.2.3', 'size': 512, 'sha256': digest})
                self.assertEqual(json.loads(output.read_text()), value)
                with self.assertRaises(FileExistsError):
                    update_manifest.generate(root, 'v1.2.3', output)
                for tag in ('v1.2.4', 'v1.2.3-rc1', '1.2.3'):
                    with self.assertRaises(ValueError):
                        update_manifest.generate(root, tag, root / 'bad.json')
                (root / 'include/release_version.h').write_text('#define FIRMFTP_VERSION \"1.2.4\"\n' + DATE)
                with self.assertRaisesRegex(ValueError, 'compiled build input'):
                    update_manifest.generate(root, 'v1.2.4', root / 'bad.json')
                (root / 'include/release_version.h').write_text('#define FIRMFTP_VERSION \"1.2.3\"\n' + DATE)
                firm.write_bytes(b'changed')
                with self.assertRaises(ValueError):
                    update_manifest.generate(root, 'v1.2.3', root / 'bad.json')

    def test_trust_bundle_pin_and_generated_header(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'config').mkdir()
            data = b'-----BEGIN CERTIFICATE-----\npublic-data\n-----END CERTIFICATE-----\n'
            (root / 'config/update-ca.pem').write_bytes(data)
            (root / 'config/update-ca.json').write_text(json.dumps({
                'selected_sha256': hashlib.sha256(data).hexdigest()}))
            update_ca.generate(root)
            header = root / 'build/generated/update_ca.h'
            expected = header.read_bytes()
            update_ca.generate(root)
            self.assertEqual(header.read_bytes(), expected)
            self.assertIn(b'public-data\\n', expected)
            (root / 'config/update-ca.pem').write_bytes(data + b'changed')
            with self.assertRaises(ValueError):
                update_ca.generate(root)
            self.assertEqual(header.read_bytes(), expected)

    def test_version_is_bounded(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'include').mkdir()
            for value in ('01.0.0', '1.0.0-rc1', '1.0', '4294967296.0.0'):
                (root / 'include/release_version.h').write_text('#define FIRMFTP_VERSION "' + value + '"\n')
                with self.assertRaises(ValueError):
                    update_manifest.release_version(root)

    def test_release_date_is_real_and_not_future(self):
        import datetime
        today = datetime.date(2026, 12, 22)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'include').mkdir()
            header = root / 'include/release_version.h'

            def write(value):
                header.write_text('#define FIRMFTP_VERSION "1.2.3"\n'
                                  '#define FIRMFTP_RELEASE_DATE "' + value + '"\n')

            for value in ('2026-12-22', '2026-12-12', '2024-02-29'):
                write(value)
                self.assertEqual(update_manifest.release_date(root, today).isoformat(), value)
            for value in ('2026-12-23', '2027-01-01', '2026-02-30', '2026-13-01',
                          '26-12-12', '2026-1-2', '2026/12/12', ''):
                write(value)
                with self.assertRaises(ValueError):
                    update_manifest.release_date(root, today)
            header.write_text('#define FIRMFTP_VERSION "1.2.3"\n')
            with self.assertRaises(ValueError):
                update_manifest.release_date(root, today)
            # A manifest is never generated for a build that would refuse
            # every clock until its release date arrives.
            write('9999-01-01')
            with self.assertRaisesRegex(ValueError, 'future'):
                update_manifest.generate(root, 'v1.2.3', root / 'update.json')

    def test_checked_in_release_date(self):
        # The real header must parse and must not disable the updater today.
        root = Path(update_manifest.__file__).resolve().parents[1]
        update_manifest.release_date(root)


if __name__ == '__main__':
    unittest.main()
