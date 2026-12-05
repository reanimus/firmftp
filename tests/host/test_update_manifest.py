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


class ManifestTests(unittest.TestCase):
    def test_checked_release(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'include').mkdir()
            (root / 'include/release_version.h').write_text('#define FIRMFTP_VERSION "1.2.3"\n')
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
                (root / 'include/release_version.h').write_text('#define FIRMFTP_VERSION \"1.2.4\"\n')
                with self.assertRaisesRegex(ValueError, 'compiled build input'):
                    update_manifest.generate(root, 'v1.2.4', root / 'bad.json')
                (root / 'include/release_version.h').write_text('#define FIRMFTP_VERSION \"1.2.3\"\n')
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


if __name__ == '__main__':
    unittest.main()
