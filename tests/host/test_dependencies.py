"""Offline submodule materialization and fail-closed patch/source validation."""
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from build import ROOT
import dependencies as deps


class Dependencies(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='dependencies-', dir=ROOT/'build/host')
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.repo = self.root/'upstream/test'
        self.repo.mkdir(parents=True)
        self.run_git('init', '-q')
        (self.repo/'lib.c').write_text('original\n')
        self.run_git('add', 'lib.c')
        self.run_git('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-qm', 'fixture')
        commit = self.run_git('rev-parse', 'HEAD')
        (self.root/'libraries').mkdir()
        (self.root/'patches').mkdir()
        patch = self.root/'patches/test.patch'
        patch.write_text('--- a/lib.c\n+++ b/lib.c\n@@ -1 +1 @@\n-original\n+patched\n')
        sha = lambda b: hashlib.sha256(b).hexdigest()
        (self.root/'libraries/test.upstream.json').write_text(json.dumps({'files': {'lib.c': sha(b'original\n')}}))
        (self.root/'dependencies.json').write_text(json.dumps({'test': {'commit': commit}}))
        self.entry = {'name': 'test', 'upstream': 'upstream/test', 'dependency': 'test',
                      'inventory': 'libraries/test.upstream.json',
                      'patches': {'patches/test.patch': deps.digest(patch)},
                      'patched_files': {'lib.c': sha(b'patched\n')}}
        self.recipe()
        self.output = self.root/'libraries/test/lib.c'

    def run_git(self, *args):
        return subprocess.check_output(['git', '-C', str(self.repo), *args], text=True, stderr=subprocess.DEVNULL).strip()

    def recipe(self):
        (self.root/'libraries/dependencies.json').write_text(json.dumps({'schema': 1, 'libraries': [self.entry]}))

    def test_fresh_preparation_and_reproducible_patch_preserve_submodule(self):
        self.assertEqual(deps.prepare(self.root), 1)
        self.assertEqual(self.output.read_text(), 'patched\n')
        self.assertEqual((self.repo/'lib.c').read_text(), 'original\n')
        self.assertEqual(self.run_git('status', '--porcelain'), '')
        self.assertEqual(deps.prepare(self.root, verify_source=True), 0)

    def test_source_export_is_offline_and_missing_sources_are_actionable(self):
        deps.prepare(self.root)
        self.repo.rename(self.root/'saved-upstream')
        self.assertEqual(deps.prepare(self.root), 0)
        self.output.unlink()
        with self.assertRaisesRegex(ValueError, 'git submodule update'):
            deps.prepare(self.root)
        self.assertFalse(self.output.exists())

    def test_modified_generated_source_is_never_overwritten(self):
        deps.prepare(self.root)
        self.output.write_text('local edits\n')
        with self.assertRaisesRegex(ValueError, 'Modified generated dependency'):
            deps.prepare(self.root)
        self.assertEqual(self.output.read_text(), 'local edits\n')

    def test_wrong_checkout_or_modified_upstream_cannot_use_cached_sources(self):
        deps.prepare(self.root)
        (self.repo/'lib.c').write_text('upstream edits\n')
        with self.assertRaisesRegex(ValueError, 'Modified submodule'):
            deps.prepare(self.root)
        self.run_git('add', 'lib.c')
        self.run_git('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-qm', 'changed')
        with self.assertRaisesRegex(ValueError, 'Wrong submodule revision'):
            deps.prepare(self.root)

    def test_patch_hash_and_result_are_checked_before_publication(self):
        patch = self.root/'patches/test.patch'
        patch.write_text(patch.read_text().replace('+patched', '+wrong'))
        with self.assertRaisesRegex(ValueError, 'Patch changed'):
            deps.prepare(self.root)
        self.entry['patches']['patches/test.patch'] = deps.digest(patch)
        self.recipe()
        with self.assertRaisesRegex(ValueError, 'does not match recorded build inputs'):
            deps.prepare(self.root)
        self.assertFalse(self.output.exists())

    def test_unexpected_files_and_symlinks_cannot_enter_build(self):
        deps.prepare(self.root)
        extra = self.output.parent/'unreviewed.c'; extra.write_text('extra\n')
        with self.assertRaisesRegex(ValueError, 'Unexpected generated'):
            deps.prepare(self.root)
        extra.unlink(); self.output.unlink(); self.output.symlink_to(self.repo/'lib.c')
        with self.assertRaisesRegex(ValueError, 'symlink'):
            deps.prepare(self.root)

    def test_inventory_cannot_escape_dependency_directory(self):
        p = self.root/'libraries/test.upstream.json'
        p.write_text(json.dumps({'files': {'../escape': '0'*64}}))
        self.entry['patched_files'] = {}; self.recipe()
        with self.assertRaisesRegex(ValueError, 'Invalid dependency path'):
            deps.prepare(self.root)
        self.assertFalse((self.root/'libraries/escape').exists())
