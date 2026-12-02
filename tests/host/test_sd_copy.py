import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock
from prepare_sd import prepare
from build import ROOT

class SdCopyTests(unittest.TestCase):
    def history(self, entries):
        data=(json.dumps({'schema':'firmftp-payload-history-v1','payloads':entries})+'\n').encode()
        (self.bundle/'payload-history.json').write_bytes(data)
        p=self.bundle/'manifest.json'; m=json.loads(p.read_text())
        m['bundle_files']['payload-history.json']=hashlib.sha256(data).hexdigest()
        p.write_text(json.dumps(m))
    def retired(self, suffix='a', role='retired', data=b'previous diagnostic', *, milestone='m0'):
        name='firmftp-'+milestone+'-debug-'+suffix*12+'.firm'
        (self.sd/'luma/payloads'/name).write_bytes(data)
        return {'filename':name,'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest(),'role':role}
    def setUp(self):
        # Retained only in the ignored host-test directory; no recursive deletion.
        self.work=Path(tempfile.mkdtemp(prefix="sd-copy-",dir=ROOT/"build/host"))
        self.bundle=self.work/"bundle"; self.bundle.mkdir()
        self.sd=self.work/"card"; (self.sd/"luma/payloads").mkdir(parents=True)
        self.files={"firmftp-m0.firm":b"test-firm", "sd/3ds/firmftp/m0.ini":b"schema=m0-v1\nexport_root=sd:/ftp/\n",
                    "sd/3ds/firmftp/m0-test.bin":b"fixture"}
        for n,b in self.files.items():
            p=self.bundle/n; p.parent.mkdir(parents=True,exist_ok=True); p.write_bytes(b)
        m={"build_id":"m0-debug-test", "bundle_files":{n:hashlib.sha256(b).hexdigest() for n,b in self.files.items()}}
        (self.bundle/"manifest.json").write_text(json.dumps(m))
        (self.sd/"boot.firm").write_bytes(b"normal boot")
        (self.sd/"luma/payloads/existing.firm").write_bytes(b"working payload")
    def test_copy_and_repeat_preserve_existing(self):
        prepare(self.bundle,self.sd); prepare(self.bundle,self.sd)
        self.assertEqual((self.sd/"boot.firm").read_bytes(),b"normal boot")
        self.assertEqual((self.sd/"luma/payloads/existing.firm").read_bytes(),b"working payload")
        self.assertTrue((self.sd/"ftp").is_dir())
    def test_different_config_fails_before_copy(self):
        (self.sd/"3ds/firmftp").mkdir(parents=True)
        p=self.sd/"3ds/firmftp/m0.ini"; p.write_bytes(b"user settings")
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd)
        self.assertEqual(p.read_bytes(),b"user settings")
        self.assertFalse((self.sd/"luma/payloads/firmftp-m0-debug-test.firm").exists())
    def test_symlink_refused(self):
        outside=self.work/"outside"; outside.mkdir()
        (self.sd/"3ds").symlink_to(outside,target_is_directory=True)
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd)
        self.assertEqual(list(outside.iterdir()),[])
    def test_corrupt_bundle_refused(self):
        (self.bundle/"firmftp-m0.firm").write_bytes(b"corrupt")
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd)
        self.assertFalse((self.sd/"3ds").exists())
    def test_wrong_destination_refused(self):
        wrong=self.work/"wrong"; wrong.mkdir()
        with self.assertRaises(ValueError): prepare(self.bundle,wrong)
    def test_m1_keeps_m0_config_and_opts_into_logs(self):
        files={"firmftp-m1.firm":b"new-firm", "sd/3ds/firmftp/m1.ini":b"schema=m0-v1\nexport_root=sd:/ftp/\nallow_log_write=0\n",
               "sd/3ds/firmftp/m0-test.bin":b"fixture"}
        for n,b in files.items(): (self.bundle/n).write_bytes(b)
        m={"milestone":"m1", "build_id":"m1-debug-test", "bundle_files":{n:hashlib.sha256(b).hexdigest() for n,b in files.items()}}
        (self.bundle/"manifest.json").write_text(json.dumps(m))
        prior=self.sd/"3ds/firmftp/m0.ini"; prior.parent.mkdir(parents=True); prior.write_bytes(b"prior settings")
        prepare(self.bundle,self.sd,enable_logs=True); prepare(self.bundle,self.sd,enable_logs=True)
        self.assertEqual(prior.read_bytes(),b"prior settings")
        self.assertIn(b"allow_log_write=1",(prior.parent/"m1.ini").read_bytes())
        self.assertEqual((self.sd/"boot.firm").read_bytes(),b"normal boot")
    def test_build_id_cannot_escape_payload_destination(self):
        p=self.bundle/"manifest.json"; m=json.loads(p.read_text()); m['build_id']='../../boot'
        p.write_text(json.dumps(m))
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd)
        self.assertFalse((self.sd/"3ds").exists())
    def test_m2_ssid_is_private_and_configuration_is_not_overwritten(self):
        from contextlib import redirect_stdout
        import io
        cfg=b'schema=m2-v1\nexport_root=sd:/ftp/\nfirmware_profile=ar6014-nwm-11264\nallow_log_write=0\nscan_ssid_hex=\n'
        files={'firmftp-m2.firm':b'm2-test','sd/3ds/firmftp/m2.ini':cfg,'sd/3ds/firmftp/m0-test.bin':b'fixture'}
        for n,b in files.items(): (self.bundle/n).write_bytes(b)
        m={'milestone':'m2','build_id':'m2-debug-test','bundle_files':{n:hashlib.sha256(b).hexdigest() for n,b in files.items()}}
        (self.bundle/'manifest.json').write_text(json.dumps(m))
        output=io.StringIO(); ssid=b'Private test AP'
        with redirect_stdout(output): prepare(self.bundle,self.sd,True,ssid)
        self.assertNotIn(ssid.decode(),output.getvalue()); self.assertNotIn(ssid.hex(),output.getvalue())
        self.assertEqual((self.bundle/'sd/3ds/firmftp/m2.ini').read_bytes(),cfg)
        installed=self.sd/'3ds/firmftp/m2.ini'
        self.assertIn(ssid.hex().encode(),installed.read_bytes())
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd,True,b'changed')
        self.assertIn(ssid.hex().encode(),installed.read_bytes())
        self.assertFalse((self.sd/'3ds/firmftp/firmware').exists())

    def test_m2_prunes_recognized_prior_milestones_including_rollback_after_copy(self):
        files={'firmftp-m2.firm':b'm2-test','sd/3ds/firmftp/m2.ini':b'schema=m2-v1\n',
               'sd/3ds/firmftp/m0-test.bin':b'fixture'}
        for n,b in files.items(): (self.bundle/n).write_bytes(b)
        m={'milestone':'m2','build_id':'m2-debug-test','bundle_files':{n:hashlib.sha256(b).hexdigest() for n,b in files.items()}}
        (self.bundle/'manifest.json').write_text(json.dumps(m))
        old=[self.retired('a','rollback',milestone='m0'),
             self.retired('b','rollback',milestone='m1'),
             self.retired('c',milestone='m2')]
        unknown=self.sd/'luma/payloads/firmftp-m1-debug-dddddddddddd.firm'; unknown.write_bytes(b'user file')
        preserved={'3ds/firmftp/m0.ini':b'prior settings','3ds/firmftp/m1.ini':b'prior settings',
                   '3ds/firmftp/m2.ini':b'private settings','3ds/firmftp/m2-test.log':b'prior log',
                   '3ds/firmftp/firmware/test.bin':b'synthetic firmware fixture'}
        for n,b in preserved.items():
            p=self.sd/n; p.parent.mkdir(parents=True,exist_ok=True); p.write_bytes(b)
        self.history(old); removed=prepare(self.bundle,self.sd,reuse_config=True)
        self.assertEqual(removed,[str(self.sd/'luma/payloads'/entry['filename']) for entry in old])
        for entry in old: self.assertFalse((self.sd/'luma/payloads'/entry['filename']).exists())
        for n,b in preserved.items(): self.assertEqual((self.sd/n).read_bytes(),b)
        self.assertEqual(unknown.read_bytes(),b'user file')
        self.assertEqual((self.sd/'boot.firm').read_bytes(),b'normal boot')
        self.assertEqual((self.sd/'luma/payloads/existing.firm').read_bytes(),b'working payload')
        self.assertEqual((self.sd/'luma/payloads/firmftp-m2-debug-test.firm').read_bytes(),b'm2-test')
        self.assertEqual(prepare(self.bundle,self.sd,reuse_config=True),[]) # Repeat is harmless.

    def test_modified_old_files_and_keep_old_are_preserved(self):
        old=[self.retired(),self.retired('b','rollback',milestone='m1')]; self.history(old)
        prepare(self.bundle,self.sd,keep_old=True)
        for entry in old:
            p=self.sd/'luma/payloads'/entry['filename']; self.assertTrue(p.exists())
            p.write_bytes(b'changed diagnostic!')
        self.assertEqual(prepare(self.bundle,self.sd),[])
        for entry in old:
            self.assertEqual((self.sd/'luma/payloads'/entry['filename']).read_bytes(),b'changed diagnostic!')

    def test_current_payload_cannot_be_pruned_by_history(self):
        p=self.bundle/'manifest.json'; m=json.loads(p.read_text())
        m['build_id']='m0-debug-cccccccccccc'; p.write_text(json.dumps(m))
        for role in ('retired','rollback'):
            self.history([{'filename':'firmftp-m0-debug-cccccccccccc.firm','bytes':9,
                           'sha256':hashlib.sha256(b'test-firm').hexdigest(),'role':role}])
            self.assertEqual(prepare(self.bundle,self.sd),[])
            self.assertEqual((self.sd/'luma/payloads/firmftp-m0-debug-cccccccccccc.firm').read_bytes(),b'test-firm')

    def test_history_cannot_name_boot_or_escape_payload_folder(self):
        for name in ('boot.firm','../boot.firm','/Volumes/Depth/boot.firm','firmftp-m0-debug-aaaaaaaaaaaa.firm/extra'):
            entry={'filename':name,'bytes':11,'sha256':hashlib.sha256(b'normal boot').hexdigest(),'role':'retired'}
            self.history([entry])
            with self.assertRaises(ValueError): prepare(self.bundle,self.sd)
            self.assertFalse((self.sd/'3ds').exists())
            self.assertEqual((self.sd/'boot.firm').read_bytes(),b'normal boot')

    def test_corrupt_history_or_symlink_refuses_before_writes(self):
        old=self.retired(); self.history([old])
        p=self.bundle/'payload-history.json'; data=p.read_bytes(); p.write_bytes(data+b' ')
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd)
        self.assertFalse((self.sd/'3ds').exists())
        p.write_bytes(data)
        target=self.sd/'luma/payloads'/old['filename']; target.unlink()
        outside=self.work/'outside.firm'; outside.write_bytes(b'previous diagnostic')
        target.symlink_to(outside)
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd)
        self.assertTrue(target.is_symlink()); self.assertEqual(outside.read_bytes(),b'previous diagnostic')
        self.assertFalse((self.sd/'3ds').exists())

    def test_copy_sync_or_readback_failure_keeps_old_payloads(self):
        old=[self.retired(),self.retired('b','rollback',milestone='m1')]; self.history(old)
        with mock.patch('prepare_sd.os.fsync',side_effect=OSError('injected sync error')):
            with self.assertRaises(OSError): prepare(self.bundle,self.sd)
        for entry in old: self.assertTrue((self.sd/'luma/payloads'/entry['filename']).exists())
        from prepare_sd import same_file
        def readback(path, data):
            return False if path.name=='firmftp-m0-debug-test.firm' else same_file(path,data)
        with mock.patch('prepare_sd.same_file',side_effect=readback):
            with self.assertRaisesRegex(ValueError,'readback mismatch'): prepare(self.bundle,self.sd)
        for entry in old: self.assertTrue((self.sd/'luma/payloads'/entry['filename']).exists())

    def publication_failure(self, phase):
        import prepare_sd as deploy
        old = self.retired()
        self.history([old])
        payload = self.sd / 'luma/payloads/firmftp-m0-debug-test.firm'
        rename = deploy.rename_exclusive
        same = deploy.same_file
        sync = deploy.sync_directory

        def failing_rename(source, target):
            if target == payload:
                raise OSError('injected publication failure')
            rename(source, target)

        def failing_sync(path):
            if path == payload.parent:
                raise OSError('injected metadata sync failure')
            sync(path)

        def failing_readback(path, data):
            return False if path == payload else same(path, data)

        callbacks = {'rename_exclusive': failing_rename,
                     'sync_directory': failing_sync, 'same_file': failing_readback}
        with mock.patch.object(deploy, phase, side_effect=callbacks[phase]):
            with self.assertRaises((OSError, ValueError)):
                prepare(self.bundle, self.sd)
        prior = self.sd / 'luma/payloads' / old['filename']
        self.assertTrue(prior.exists())
        if phase == 'rename_exclusive':
            self.assertFalse(payload.exists())
        else:
            self.assertEqual(payload.read_bytes(), b'test-firm')
        self.assertEqual(prepare(self.bundle, self.sd), [str(prior)])
        self.assertEqual(payload.read_bytes(), b'test-firm')
        self.assertFalse(prior.exists())

    def test_failed_publication_preserves_old_payload_until_retry(self):
        self.publication_failure('rename_exclusive')

    def test_failed_metadata_sync_preserves_old_payload_until_retry(self):
        self.publication_failure('sync_directory')

    def test_failed_final_readback_preserves_old_payload_until_retry(self):
        self.publication_failure('same_file')

    def test_reuse_config_preserves_private_bytes_without_prompt(self):
        from contextlib import redirect_stdout
        import io
        p=self.sd/'3ds/firmftp/m0.ini'; p.parent.mkdir(parents=True)
        private=b'private local settings\n'; p.write_bytes(private)
        output=io.StringIO()
        with redirect_stdout(output): prepare(self.bundle,self.sd,reuse_config=True)
        self.assertEqual(p.read_bytes(),private); self.assertNotIn('private local settings',output.getvalue())
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd,reuse_config=True,enable_logs=True)

    def test_reuse_config_requires_existing_bounded_file(self):
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd,reuse_config=True)
        p=self.sd/'3ds/firmftp/m0.ini'; p.parent.mkdir(parents=True); p.write_bytes(b'x'*513)
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd,reuse_config=True)
        self.assertFalse((self.sd/'luma/payloads/firmftp-m0-debug-test.firm').exists())

    def wifi_bundle(self):
        files={'firmftp-m3.firm':b'm3-test','sd/3ds/firmftp/m3.ini':(ROOT/'config/legacy/wifi.ini').read_bytes(),
               'sd/3ds/firmftp/m0-test.bin':b'fixture'}
        for n,b in files.items(): (self.bundle/n).write_bytes(b)
        m={'milestone':'m3','build_id':'m3-debug-test','bundle_files':{n:hashlib.sha256(b).hexdigest() for n,b in files.items()}}
        (self.bundle/'manifest.json').write_text(json.dumps(m))
        p=self.sd/'3ds/firmftp/m2.ini'; p.parent.mkdir(parents=True)
        p.write_bytes(b'# Private selection\r\nschema=m2-v1\r\nexport_root=sd:/ftp/\r\nfirmware_profile=ar6014-nwm-11264\r\nallow_log_write=1\r\nscan_ssid_hex=536563726574\r\n')
        return p

    def test_m3_migration_keeps_original_private_and_prunes_known_m2(self):
        from contextlib import redirect_stdout
        import io
        prior=self.wifi_bundle(); original=prior.read_bytes()
        old=self.retired('e','rollback',milestone='m2'); self.history([old])
        output=io.StringIO()
        with redirect_stdout(output):
            removed=prepare(self.bundle,self.sd,from_m2_config=True)
            self.assertEqual(prepare(self.bundle,self.sd,from_m2_config=True),[])
        self.assertEqual(len(removed),1); self.assertEqual(prior.read_bytes(),original)
        self.assertEqual((prior.parent/'m3.ini').read_bytes(),b'schema=m3-preflight-v1\nexport_root=sd:/ftp/\nfirmware_profile=ar6014-nwm-11264\nallow_log_write=1\nssid=Secret\nwifi_auth=passphrase\n')
        self.assertNotIn('Secret',output.getvalue()); self.assertNotIn('536563726574',output.getvalue())
        self.assertNotIn(b'536563726574',(self.bundle/'sd/3ds/firmftp/m3.ini').read_bytes())
        self.assertEqual((self.sd/'boot.firm').read_bytes(),b'normal boot')

    def test_m3_migration_rejects_bad_or_extra_config_before_payload_copy(self):
        prior=self.wifi_bundle(); original=prior.read_bytes()
        cases=[b'',b'x'*513,original+b'schema=m2-v1\n',original+b'password=private\n',
               original.replace(b'536563726574',b''),original.replace(b'536563726574',b'01a'),
               original.replace(b'm2-v1',b'm3-preflight-v1'),original.replace(b'sd:/ftp/',b'sd:/'),
               original.replace(b'11264',b'00000'),original+b'\x00']
        for data in cases:
            prior.write_bytes(data)
            with self.assertRaises(ValueError): prepare(self.bundle,self.sd,from_m2_config=True)
            self.assertEqual(prior.read_bytes(),data)
            self.assertFalse((prior.parent/'m3.ini').exists())
            self.assertFalse((self.sd/'luma/payloads/firmftp-m3-debug-test.firm').exists())

    def test_m3_migration_refuses_existing_different_file_or_symlink(self):
        prior=self.wifi_bundle(); existing=prior.parent/'m3.ini'; existing.write_bytes(b'user config')
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd,from_m2_config=True)
        self.assertEqual(existing.read_bytes(),b'user config')
        existing.unlink(); data=prior.read_bytes(); prior.unlink()
        outside=self.work/'outside.ini'; outside.write_bytes(data); prior.symlink_to(outside)
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd,from_m2_config=True)
        self.assertEqual(outside.read_bytes(),data); self.assertFalse(existing.exists())

    def test_m3_migration_no_silent_override(self):
        self.wifi_bundle()
        for args in ({'reuse_config':True},{'enable_logs':True},{'ssid':b'AP'}):
            with self.assertRaises(ValueError): prepare(self.bundle,self.sd,from_m2_config=True,**args)
        self.assertFalse((self.sd/'luma/payloads/firmftp-m3-debug-test.firm').exists())

    def test_m3_migration_default_logging_remains_off(self):
        prior=self.wifi_bundle(); prior.write_bytes(prior.read_bytes().replace(b'allow_log_write=1\r\n',b''))
        prepare(self.bundle,self.sd,from_m2_config=True)
        self.assertIn(b'allow_log_write=0\n',(prior.parent/'m3.ini').read_bytes())

    def test_m3_new_selection_and_old_milestone_migration_rejection(self):
        with self.assertRaises(ValueError): prepare(self.bundle,self.sd,from_m2_config=True)
        self.wifi_bundle(); prepare(self.bundle,self.sd,ssid=b'new AP',enable_logs=True)
        private=(self.sd/'3ds/firmftp/m3.ini').read_bytes()
        self.assertIn(b'ssid=new AP',private)
        self.assertIn(b'allow_log_write=1',private)

    def test_new_utf8_selection_and_hex_fallback(self):
        from contextlib import redirect_stdout
        from wifi_config import parse
        import io
        self.wifi_bundle()
        target=self.sd/'3ds/firmftp/m3.ini'
        for ssid in (' Café #= 🎮 '.encode(), b'\xff\x00'):
            output=io.StringIO()
            with redirect_stdout(output): prepare(self.bundle,self.sd,ssid=ssid)
            self.assertEqual(parse(target.read_bytes(),'m3-preflight-v1')[1],ssid)
            self.assertNotIn(ssid.hex(),output.getvalue())
            if ssid.startswith(b' '): self.assertIn(b'ssid='+ssid,target.read_bytes())
            else: self.assertIn(b'scan_ssid_hex=ff00',target.read_bytes())
            target.unlink() # Only this test's synthetic configuration.

    def test_migrate_utf8_to_old_bundle_keeps_hex_compatibility(self):
        from wifi_config import parse
        prior=self.wifi_bundle()
        prior.write_bytes(prior.read_bytes().replace(b'scan_ssid_hex=536563726574', 'ssid=Café'.encode()))
        cfg=self.bundle/'sd/3ds/firmftp/m3.ini'
        cfg.write_bytes(cfg.read_bytes().replace(b'\nssid=\n',b'\nscan_ssid_hex=\n'))
        mp=self.bundle/'manifest.json'; m=json.loads(mp.read_text())
        m['bundle_files']['sd/3ds/firmftp/m3.ini']=hashlib.sha256(cfg.read_bytes()).hexdigest()
        mp.write_text(json.dumps(m))
        prepare(self.bundle,self.sd,from_m2_config=True)
        data=(prior.parent/'m3.ini').read_bytes()
        self.assertIn(b'scan_ssid_hex=436166c3a9',data)
        self.assertEqual(parse(data,'m3-preflight-v1')[1],'Café'.encode())

    def test_m4_reuses_wifi_and_never_installs_blank_ftp_credentials(self):
        self.wifi_bundle();prepare(self.bundle,self.sd,ssid=b'private AP',enable_logs=True)
        wifi=self.sd/'3ds/firmftp/m3.ini';before=wifi.read_bytes()
        mp=self.bundle/'manifest.json';m=json.loads(mp.read_text())
        m['milestone']='m4';m['build_id']='m4-debug-test'
        (self.bundle/'firmftp-m3.firm').rename(self.bundle/'firmftp-m4.firm')
        m['bundle_files']['firmftp-m4.firm']=m['bundle_files'].pop('firmftp-m3.firm')
        public=b'username=\npassword=\n'
        (self.bundle/'sd/3ds/firmftp/m4.ini').write_bytes(public)
        m['bundle_files']['sd/3ds/firmftp/m4.ini']=hashlib.sha256(public).hexdigest()
        mp.write_text(json.dumps(m));prepare(self.bundle,self.sd,reuse_config=True)
        self.assertEqual(wifi.read_bytes(),before)
        self.assertFalse((wifi.parent/'m4.ini').exists())
        self.assertTrue((self.sd/'luma/payloads/firmftp-m4-debug-test.firm').exists())

    def test_m5_reuses_wifi_and_preserves_private_upload_configuration(self):
        self.wifi_bundle();prepare(self.bundle,self.sd,ssid=b'private AP',enable_logs=True)
        wifi=self.sd/'3ds/firmftp/m3.ini';before=wifi.read_bytes()
        private=wifi.parent/'m4.ini';private.write_bytes(b'private sentinel\nallow_writes=1\n')
        mp=self.bundle/'manifest.json';m=json.loads(mp.read_text())
        m['milestone']='m5';m['build_id']='m5-debug-test'
        (self.bundle/'firmftp-m3.firm').rename(self.bundle/'firmftp-m5.firm')
        m['bundle_files']['firmftp-m5.firm']=m['bundle_files'].pop('firmftp-m3.firm')
        mp.write_text(json.dumps(m));prepare(self.bundle,self.sd,reuse_config=True)
        self.assertEqual(wifi.read_bytes(),before)
        self.assertEqual(private.read_bytes(),b'private sentinel\nallow_writes=1\n')
        self.assertTrue((self.sd/'luma/payloads/firmftp-m5-debug-test.firm').exists())

if __name__=="__main__": unittest.main()
