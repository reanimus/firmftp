import json
import os
from pathlib import Path
import tempfile
import subprocess
import sys
import unittest
from unittest.mock import patch
import package
from build import ROOT

class PackageTests(unittest.TestCase):
    def setUp(self):
        self.root=Path(tempfile.mkdtemp(prefix="package-",dir=ROOT/"build/host"))
        self.out=self.root/"build/debug"; self.out.mkdir(parents=True)
        host=self.root/"build/host"; host.mkdir()
        self.m={"build_input_sha256":"current","artifacts":{}}
        (self.out/"verified.json").write_text(json.dumps(self.m))
        (host/"verified.json").write_text(json.dumps({"build_input_sha256":"current"}))
        self.a=patch.object(package,"ROOT",self.root); self.a.start(); self.addCleanup(self.a.stop)
        self.b=patch.object(package,"source_identity",return_value=("current",{})); self.b.start(); self.addCleanup(self.b.stop)
    def test_missing_success_sentinel(self):
        (self.out/"verified.json").unlink()
        with self.assertRaises(FileNotFoundError): package.checked_manifest("debug")

    def test_bundled_clients_run_without_checkout_imports(self):
        tools = self.root / 'standalone'
        tools.mkdir()
        for name in package.BUNDLE_TOOLS:
            (tools / name).write_bytes((ROOT / 'tools' / name).read_bytes())
        env = dict(os.environ, PYTHONPATH='')
        for script in sorted(tools.glob('*client.py')):
            with self.subTest(script=script.name):
                result = subprocess.run([sys.executable, str(script), '--help'],
                                        cwd=tools, env=env, capture_output=True, timeout=10)
                self.assertEqual(result.returncode, 0, result.stderr.decode())
    def test_changed_source(self):
        with patch.object(package,"source_identity",return_value=("changed",{})),self.assertRaises(ValueError):
            package.checked_manifest("debug")
    def test_changed_host_tests(self):
        (self.root/"build/host/verified.json").write_text('{"build_input_sha256":"old"}')
        with self.assertRaises(ValueError): package.checked_manifest("debug")
    def test_tampered_artifact(self):
        self.m["artifacts"]={"firmftp.firm":"not-the-hash"}
        (self.out/"verified.json").write_text(json.dumps(self.m))
        (self.out/"firmftp.firm").write_bytes(b"tampered")
        with self.assertRaises(ValueError): package.checked_manifest("debug")

    def test_current_guides_exclude_historical_run_records(self):
        docs=self.root/'docs'; docs.mkdir()
        evidence=self.root/'tests/hardware'; evidence.mkdir(parents=True)
        gallery=docs/'screenshots'; gallery.mkdir()
        public=[docs/'RELEASE.md',gallery/'main-menu.png',evidence/'result-template.txt']
        for p in public: p.write_text('public fixture')
        history=docs/'history'; history.mkdir()
        (history/'old-guide.md').write_text('historical record')
        for name in ('result.json','console.log','request.md','private.pcap','events.log.raw','firmware.bin','.DS_Store'):
            (evidence/name).write_text('must not enter package')
        self.assertEqual(set(package.documentation_files()),set(public))

    def test_documentation_cannot_follow_symlinks(self):
        docs=self.root/'docs'; docs.mkdir()
        outside=self.root/'private.txt'; outside.write_text('must not enter package')
        (docs/'RELEASE.md').symlink_to(outside)
        with self.assertRaisesRegex(ValueError,'regular workspace files'):
            package.documentation_files()

    def test_bundle_does_not_replace_active_hardware_request(self):
        active = self.root/'TEST_REQUEST.md'
        active.write_text('Completed operator request and result')
        files = {'TEST_REQUEST.md': b'Artifact-specific smoke check'}
        package.write_bundle(files, 'firmftp-debug-123456789abc')
        self.assertEqual(active.read_text(), 'Completed operator request and result')
        self.assertEqual((self.root/'dist/firmftp-debug-123456789abc/TEST_REQUEST.md').read_bytes(),
                         files['TEST_REQUEST.md'])
        with self.assertRaisesRegex(ValueError, 'Refusing to replace'):
            package.write_bundle({'TEST_REQUEST.md': b'Different'}, 'firmftp-debug-123456789abc')
        self.assertEqual(active.read_text(), 'Completed operator request and result')

    def test_source_patch_replays_renames_and_deletions(self):
        def git(*args, **kwargs):
            return subprocess.run(['git', *args],cwd=self.root,check=True,capture_output=True,**kwargs)
        git('init','-q')
        source=self.root/'source';source.mkdir()
        old=source/'old_name.c';old.write_text('int original;\n')
        removed=source/'obsolete.c';removed.write_text('int obsolete;')
        docs=self.root/'docs';docs.mkdir();historical=docs/'history.md';historical.write_text('historical')
        git('add','source','docs')
        git('-c','user.name=Host Test','-c','user.email=host-test@example.invalid','commit','-qm','fixture')
        new=source/'descriptive_name.c';old.rename(new);removed.unlink();historical.unlink()
        delta=package.source_patch([new])
        self.assertNotIn(b'history.md',delta)
        self.assertIn(b'+++ /dev/null',delta)
        new.unlink();old.write_text('int original;\n');removed.write_text('int obsolete;')
        git('apply','--check','-',input=delta)
        git('apply','-',input=delta)
        self.assertEqual(new.read_text(),'int original;\n')
        self.assertFalse(old.exists());self.assertFalse(removed.exists())

if __name__=="__main__": unittest.main()
