import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from build import ROOT, public_config
from profile_header import generate

class ProfileTests(unittest.TestCase):
    def test_vendored_sha_sources_are_pinned_and_unmodified(self):
        index=json.loads((ROOT/'libraries/tinycrypt.upstream.json').read_text())
        for name,want in index['files'].items():
            self.assertEqual(hashlib.sha256((ROOT/'libraries/tinycrypt'/name).read_bytes()).hexdigest(),want)
    def test_public_configuration_cannot_package_private_settings(self):
        for file,schema in (('legacy/scan.ini','m2-v1'),('legacy/wifi.ini','m3-preflight-v1')):
            cfg=(ROOT/'config'/file).read_text(); public_config(cfg,schema)
            setting='ssid=' if '\nssid=' in cfg else 'scan_ssid_hex='
            for wrong in (cfg.replace(setting,setting+'415021'),
                          cfg+('scan_ssid_hex=\n' if setting=='ssid=' else 'ssid=\n'),
                          cfg+'password=example\n',cfg+'schema='+schema+'\n',cfg.replace('ar6014-nwm-11264','ar6002')):
                with self.assertRaises(RuntimeError): public_config(wrong,schema)
    def test_profile_header_reproducible_and_rejects_unsupported_protocol(self):
        root=Path(tempfile.mkdtemp(prefix='profile-',dir=ROOT/'build/host'))
        source=ROOT/'config/firmware-profiles.json'; a=root/'a.h'; b=root/'b.h'
        generate(source,a); generate(source,b); self.assertEqual(a.read_bytes(),b.read_bytes())
        data=json.loads(source.read_text()); data['profiles'][0]['htc_protocol']=3
        other=root/'profile.json'; other.write_text(json.dumps(data))
        with self.assertRaises(ValueError): generate(other,root/'refused.h')
        self.assertFalse((root/'refused.h').exists())
    def test_plaintext_runtime_files_cannot_enter_source_bundle(self):
        import build
        root=Path(tempfile.mkdtemp(prefix='private-exclusion-',dir=ROOT/'build/host'))
        (root/'config').mkdir()
        for name in ('m3-psk.txt','m3-psk-incomplete.tmp'):
            p=root/'config'/name; p.write_bytes(b'public test sentinel')
            try:
                with patch.object(build,'ROOT',root),self.assertRaisesRegex(RuntimeError,'Private console inputs'):
                    build.source_files()
            finally: p.unlink()
