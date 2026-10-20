import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import hardware_request
from payload_history import refreshed_history
import hashlib


class HardwareRequestTests(unittest.TestCase):
    def test_request_tracks_canonical_inventories_and_artifact(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root/'config').mkdir()
            deps = json.loads((hardware_request.ROOT/'dependencies.json').read_text())
            profiles = json.loads((hardware_request.ROOT/'config/firmware-profiles.json').read_text())
            deps['wpa_supplicant']['commit'] = '9'*40
            profiles['profiles'][0]['blobs'][0]['sha256'] = 'a'*64
            (root/'dependencies.json').write_text(json.dumps(deps))
            (root/'config/firmware-profiles.json').write_text(json.dumps(profiles))
            manifest = dict(build_id='firmftp-release-123456789abc', mode='release',
                            source_revision='revision', dirty=True,
                            source_patch_sha256='patch', build_input_sha256='input',
                            validation=dict(bytes=512, sha256='hash'))
            with patch.object(hardware_request, 'ROOT', root):
                text = hardware_request.request(manifest)
            self.assertIn('SMOKE-firmftp-release-123456789abc', text)
            self.assertIn('9'*40, text)
            self.assertIn('a'*64, text)
            self.assertNotIn('WEP-KEY-LIFETIME-001', text)
            self.assertIn('--reuse-config --keep-old', text)


class PayloadHistoryTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.bundles = self.root/'dist'
        self.bundle = self.bundles/'firmftp-debug-123456789abc'
        self.bundle.mkdir(parents=True)
        self.history = self.root/'history.json'
        self.empty = dict(schema='firmftp-payload-history-v1', payloads=[])
        self.history.write_text(json.dumps(self.empty))
        self.data = b'FIRM' + bytes(508)
        self.payload = self.bundle/'firmftp.firm'
        self.payload.write_bytes(self.data)
        digest = hashlib.sha256(self.data).hexdigest()
        self.manifest = dict(build_id=self.bundle.name, artifacts={'firmftp.firm': digest},
                             bundle_files={'firmftp.firm': digest},
                             validation=dict(bytes=len(self.data), sha256=digest))
        (self.bundle/'manifest.json').write_text(json.dumps(self.manifest))

    def test_verified_refresh_preserves_existing_roles_and_is_read_only(self):
        result = json.loads(refreshed_history(self.bundles, self.history))
        self.assertEqual(result['payloads'][0]['filename'], self.bundle.name+'.firm')
        self.assertEqual(json.loads(self.history.read_text()), self.empty)
        result['payloads'][0]['role'] = 'rollback'
        self.history.write_text(json.dumps(result))
        self.assertEqual(json.loads(refreshed_history(self.bundles, self.history)), result)

    def test_tampered_bundle_and_conflicting_history_are_refused(self):
        result = json.loads(refreshed_history(self.bundles, self.history))
        self.payload.write_bytes(b'FIRM' + bytes([1])*508)
        with self.assertRaisesRegex(ValueError, 'hash/size mismatch'):
            refreshed_history(self.bundles, self.history)
        self.payload.write_bytes(self.data)
        result['payloads'][0]['sha256'] = '0'*64
        self.history.write_text(json.dumps(result))
        with self.assertRaisesRegex(ValueError, 'Conflicting'):
            refreshed_history(self.bundles, self.history)

    def test_symlink_and_member_escape_are_refused(self):
        self.payload.unlink()
        outside = self.root/'outside.firm'
        outside.write_bytes(self.data)
        self.payload.symlink_to(outside)
        with self.assertRaisesRegex(ValueError, 'Invalid FIRM'):
            refreshed_history(self.bundles, self.history)
        self.manifest['artifacts'] = {'../outside.firm': '0'*64}
        (self.bundle/'manifest.json').write_text(json.dumps(self.manifest))
        with self.assertRaisesRegex(ValueError, 'one local FIRM'):
            refreshed_history(self.bundles, self.history)


if __name__ == '__main__':
    unittest.main()
