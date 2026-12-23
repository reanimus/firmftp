"""Exact-commit reuse, CI waiting/failure paths and release asset validation."""
import copy
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
import zipfile
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import ci_release

SHA = 'a' * 40
REPO = 'owner/firmftp'


def run(**overrides):
    value = dict(id=12, head_sha=SHA, path=ci_release.WORKFLOW, event='push',
                 head_repository={'full_name': REPO}, status='completed', conclusion='success')
    value.update(overrides)
    return value


class ReuseTests(unittest.TestCase):
    def select(self, batches, artifacts=None, timeout=200):
        clock = [0]
        calls = []
        def api(method, path, payload=None):
            calls.append((method, path, payload))
            if method == 'POST':
                return None
            if '/artifacts?' in path:
                return {'artifacts': artifacts if artifacts is not None else
                        [{'name': ci_release.ARTIFACT, 'expired': False}]}
            index = min(int(clock[0] / 20), len(batches) - 1)
            return {'workflow_runs': batches[index]}
        def sleep(seconds):
            clock[0] += seconds
        result = ci_release.select_run(api, REPO, SHA, 'v1.3.1', timeout=timeout,
                                       now=lambda: clock[0], sleep=sleep,
                                       report=lambda *args, **kwargs: None)
        return result, calls

    def test_success_reuses_without_dispatch(self):
        result, calls = self.select([[run()]])
        self.assertEqual(result, 12)
        self.assertFalse(any(c[0] == 'POST' for c in calls))
        self.assertIn('head_sha=' + SHA, calls[0][1])

    def test_waits_for_pending_build_and_formatting(self):
        result, calls = self.select([[run(status='in_progress', conclusion=None)]] * 7 + [[run()]])
        self.assertEqual(result, 12)
        self.assertFalse(any(c[0] == 'POST' for c in calls))

    def test_rejects_wrong_revision_workflow_repository_and_pr(self):
        bad = [run(head_sha='b' * 40), run(path='.github/workflows/other.yml'),
               run(event='pull_request'), run(head_repository={'full_name': 'fork/firmftp'})]
        self.assertEqual(ci_release.trusted_runs(bad, REPO, SHA), [])
        result, calls = self.select([bad] * 6 + [[run(event='workflow_dispatch')]])
        self.assertEqual(result, 12)
        self.assertEqual([c[2] for c in calls if c[0] == 'POST'], [{'ref': 'v1.3.1'}])

    def test_failure_does_not_fall_back_to_older_success(self):
        for conclusion in ('failure', 'cancelled', 'timed_out'):
            with self.subTest(conclusion=conclusion), self.assertRaisesRegex(ValueError, 'failed/cancelled'):
                self.select([[run(id=11), run(conclusion=conclusion)]])

    def test_absent_or_expired_artifacts_dispatch_once_then_timeout(self):
        for artifacts in ([], [{'name': ci_release.ARTIFACT, 'expired': True}]):
            posts = []
            clock = [0]
            def api(method, path, payload=None):
                if method == 'POST': posts.append(payload); return None
                return {'artifacts': artifacts} if '/artifacts?' in path else {'workflow_runs': [run()]}
            def sleep(seconds): clock[0] += seconds
            with self.assertRaisesRegex(ValueError, 'Timed out'):
                ci_release.select_run(api, REPO, SHA, 'v1.3.1', timeout=200,
                                      now=lambda: clock[0], sleep=sleep, report=lambda *a, **k: None)
            self.assertEqual(posts, [{'ref': 'v1.3.1'}])


class ReleaseDateTests(unittest.TestCase):
    def test_tag_run_warns_only_for_a_stale_date(self):
        import datetime
        today = datetime.date(2026, 12, 22)
        for days in (0, 1, 30):
            self.assertIsNone(ci_release.stale_release_date(
                today - datetime.timedelta(days=days), today))
        warning = ci_release.stale_release_date(today - datetime.timedelta(days=31), today)
        self.assertIn('31 days old', warning)


class StageTests(unittest.TestCase):
    def test_verified_bundles_round_trip_and_reject_stale_inputs(self):
        # Native validation has its own tests. Exercise the bridge from its
        # verified manifests and immutable ZIPs to the publishable inventory.
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'include').mkdir()
            (root / 'include/release_version.h').write_text(
                '#define FIRMFTP_VERSION "1.3.1"\n#define FIRMFTP_RELEASE_DATE "2026-01-02"\n')
            (root / 'docs').mkdir()
            (root / 'docs/RELEASE-NOTES.md').write_text('Release notes')
            (root / 'dist').mkdir()
            manifests = {}
            for mode in ('debug', 'release'):
                out = root / 'build' / mode
                out.mkdir(parents=True)
                firm = b'FIRM' + bytes(508)
                (out / 'firmftp.firm').write_bytes(firm)
                manifest = dict(dirty=False, source_revision=SHA,
                                build_id='firmftp-' + mode + '-123456789abc',
                                build_input_sha256='b' * 64,
                                artifacts={'firmftp.firm': hashlib.sha256(firm).hexdigest()})
                manifests[mode] = (out, manifest)
                with zipfile.ZipFile(root / 'dist' / (manifest['build_id'] + '.zip'), 'w') as bundle:
                    bundle.writestr('manifest.json', json.dumps(manifest))
                    bundle.writestr('firmftp.firm', firm)
            def generate(source, tag, destination):
                self.assertEqual(tag, 'v1.3.1')
                destination.write_text(json.dumps(dict(schema=1, version='1.3.1', size=512,
                    sha256=ci_release.digest(source / 'build/release/firmftp.firm'))))
            with mock.patch('package.checked_manifest', side_effect=lambda mode: manifests[mode]), \
                    mock.patch('update_manifest.generate', side_effect=generate):
                ci_release.stage(root, root / 'candidate')
                ci_release.prepare(root / 'candidate', root / 'assets', SHA, 'v1.3.1', '1.3.1')
                self.assertEqual((root / 'assets/firmftp-v1.3.1.firm').read_bytes(), firm)
                for key, value, message in [('dirty', True, 'clean committed'),
                                            ('source_revision', 'c' * 40, 'revisions differ'),
                                            ('build_input_sha256', 'c' * 64, 'Bundle differs')]:
                    with self.subTest(key=key):
                        manifest = manifests['release'][1]
                        original = manifest[key]
                        manifest[key] = value
                        with self.assertRaisesRegex(ValueError, message):
                            ci_release.stage(root, root / 'rejected')
                        self.assertFalse((root / 'rejected').exists())
                        manifest[key] = original
                archive = root / 'dist' / (manifest['build_id'] + '.zip')
                with zipfile.ZipFile(archive, 'w') as bundle:
                    bundle.writestr('manifest.json', json.dumps(manifest))
                    bundle.writestr('firmftp.firm', b'corrupt')
                with self.assertRaisesRegex(ValueError, 'Bundle FIRM differs'):
                    ci_release.stage(root, root / 'rejected')


class AssetTests(unittest.TestCase):
    def fixture(self, root):
        candidate = root / 'candidate'
        candidate.mkdir()
        files = {'firmftp.firm': b'FIRM' + bytes(508), 'RELEASE_NOTES.md': b'Notes',
                 'firmftp-debug-123456789abc.zip': b'debug',
                 'firmftp-release-123456789abc.zip': b'release'}
        files['update.json'] = json.dumps(dict(schema=1, version='1.3.1', size=512,
                                      sha256=hashlib.sha256(files['firmftp.firm']).hexdigest())).encode()
        for name, data in files.items(): (candidate / name).write_bytes(data)
        record = dict(schema=1, commit=SHA, version='1.3.1',
                      files={name: hashlib.sha256(data).hexdigest() for name, data in files.items()})
        (candidate / 'candidate.json').write_text(json.dumps(record))
        return candidate, record

    def test_stable_and_prerelease(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            candidate, _ = self.fixture(root)
            for tag in ('v1.3.1', 'v1.3.1-rc.1'):
                out = root / tag
                ci_release.prepare(candidate, out, SHA, tag, '1.3.1')
                self.assertEqual((out / ('firmftp-' + tag + '.firm')).read_bytes(), (candidate / 'firmftp.firm').read_bytes())
                self.assertEqual((out / 'update.json').exists(), '-' not in tag)
                self.assertNotIn('RELEASE_NOTES.md', (out / 'SHA256SUMS').read_text())
                for line in (out / 'SHA256SUMS').read_text().splitlines():
                    expected, name = line.split('  ')
                    self.assertEqual(expected, ci_release.digest(out / name))
                with self.assertRaises(FileExistsError):
                    ci_release.prepare(candidate, out, SHA, tag, '1.3.1')

    def test_mismatched_or_modified_candidate(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            candidate, record = self.fixture(root)
            for key, value in (('commit', 'b' * 40), ('version', '1.3.0'), ('schema', 2),
                               ('files', {'../escape': '0' * 64})):
                changed = copy.deepcopy(record)
                changed[key] = value
                (candidate / 'candidate.json').write_text(json.dumps(changed))
                with self.assertRaises(ValueError):
                    ci_release.prepare(candidate, root / 'out', SHA, 'v1.3.1', '1.3.1')
                self.assertFalse((root / 'out').exists())
            (candidate / 'candidate.json').write_text(json.dumps(record))
            with self.assertRaisesRegex(ValueError, 'Tag differs'):
                ci_release.prepare(candidate, root / 'out', SHA, 'v1.3.2', '1.3.1')
            (candidate / 'firmftp.firm').write_bytes(b'bad')
            with self.assertRaisesRegex(ValueError, 'checksum'):
                ci_release.prepare(candidate, root / 'out', SHA, 'v1.3.1', '1.3.1')


if __name__ == '__main__':
    unittest.main()
