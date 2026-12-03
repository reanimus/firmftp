import contextlib
import hashlib
import io
from pathlib import Path
import tempfile
import subprocess
import unittest
from unittest import mock
import setup_auth
from build import ROOT

class AuthSetupTests(unittest.TestCase):
    def setUp(self):
        self.work=Path(tempfile.mkdtemp(prefix='auth-',dir=ROOT/'build/host'))
        self.sd=self.work/'card'; (self.sd/'luma/payloads').mkdir(parents=True)
        self.project=self.sd/'3ds/firmftp'; self.project.mkdir(parents=True)
        self.config=self.project/'m3.ini'
        self.config.write_text('schema=m3-preflight-v1\nexport_root=sd:/ftp/\nfirmware_profile=ar6014-nwm-11264\nscan_ssid_hex=49454545\nallow_log_write=1\n')
        self.dest=self.project/'m3-auth.bin'
        (self.sd/'boot.firm').write_bytes(b'original normal boot')
        self.marker=self.project/('nonce-'+'1'*32+'-00.used'); self.marker.write_bytes(b'1')
    def prepare(self,renew=False):
        output=io.StringIO()
        with contextlib.redirect_stdout(output): setup_auth.prepare(self.sd,b'password',renew=renew)
        self.assertNotIn('IEEE',output.getvalue()); self.assertNotIn('password',output.getvalue())
        return self.dest.read_bytes()
    def test_device_mode_has_no_host_pool_or_marker_writes(self):
        self.config.write_bytes(self.config.read_bytes()+b'wifi_auth=passphrase\n')
        with mock.patch.object(setup_auth,'make_material',side_effect=AssertionError('host pool forbidden')):
            with contextlib.redirect_stdout(io.StringIO()): setup_auth.prepare(self.sd,b'password')
            self.assertFalse(self.dest.exists())
            p=self.project/'m3-psk.txt'; self.assertEqual(p.read_bytes(),b'password')
            before=p.stat().st_mtime_ns
            self.dest.write_bytes(b'legacy saved private input')
            with contextlib.redirect_stdout(io.StringIO()): setup_auth.prepare(self.sd,b'password')
            self.assertEqual(p.stat().st_mtime_ns,before)
            self.assertEqual(self.dest.read_bytes(),b'legacy saved private input')
            self.assertEqual(self.marker.read_bytes(),b'1')
            with self.assertRaises(ValueError): setup_auth.prepare(self.sd,b'different password')
            with self.assertRaises(ValueError): setup_auth.prepare(self.sd,b'password',renew=True)
            self.assertEqual(p.read_bytes(),b'password')
    def test_device_mode_failed_write_removes_only_owned_file(self):
        self.config.write_bytes(self.config.read_bytes()+b'wifi_auth=passphrase\n')
        with mock.patch.object(setup_auth.os,'fsync',side_effect=OSError('injected')):
            with self.assertRaises(OSError): setup_auth.prepare(self.sd,b'password')
        self.assertFalse((self.project/'m3-psk.txt').exists())
        self.assertFalse(self.dest.exists()); self.assertEqual(self.marker.read_bytes(),b'1')
    def test_pbkdf2_standard_vector_and_private_layout(self):
        data=self.prepare()
        self.assertEqual(len(data),1148); self.assertTrue(setup_auth.check_existing(data))
        self.assertEqual(data[28:32],b'IEEE'); self.assertEqual(data[32:60],bytes(28))
        # Published WPA2 passphrase/SSID test vector; these are synthetic inputs.
        self.assertEqual(data[60:92].hex(),'f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e')
        self.assertEqual(len({data[92+32*i:124+32*i] for i in range(32)}),32)
        self.assertNotIn(b'password',data)
        self.assertEqual((self.sd/'boot.firm').read_bytes(),b'original normal boot')
        self.assertEqual(self.marker.read_bytes(),b'1')
    def test_plaintext_ssid_matches_legacy_salt_and_preserves_utf8_spaces(self):
        original=self.config.read_bytes()
        for ssid in (b'IEEE', ' Café #= 🎮 '.encode()):
            self.config.write_bytes(original.replace(b'scan_ssid_hex=49454545',b'ssid='+ssid))
            data=self.prepare(renew=self.dest.exists())
            self.assertEqual(data[9],len(ssid)); self.assertEqual(data[28:60],ssid.ljust(32,b'\0'))
            self.assertEqual(data[60:92],hashlib.pbkdf2_hmac('sha1',b'password',ssid,4096,32))
        self.assertEqual(self.marker.read_bytes(),b'1')
    def test_mixed_ssid_formats_refuse_before_changing_auth(self):
        old=self.prepare()
        self.config.write_bytes(self.config.read_bytes()+b'ssid=PRIVATE\n')
        with self.assertRaises(ValueError) as cm: self.prepare(True)
        self.assertNotIn('PRIVATE',str(cm.exception)); self.assertEqual(self.dest.read_bytes(),old)
    def test_explicit_renew_and_existing_file_protection(self):
        old=self.prepare()
        with self.assertRaises(ValueError): self.prepare()
        self.assertEqual(self.dest.read_bytes(),old)
        new=self.prepare(True); self.assertNotEqual(new[12:28],old[12:28])
        self.assertNotEqual(new[92:1116],old[92:1116]); self.assertEqual(new[60:92],old[60:92])
        self.assertEqual(self.marker.read_bytes(),b'1')
        self.dest.write_bytes(b'unknown private file')
        with self.assertRaises(ValueError): self.prepare(True)
        self.assertEqual(self.dest.read_bytes(),b'unknown private file')
    def test_io_failure_keeps_old_and_cleans_only_created_temp(self):
        old=self.prepare()
        unrelated=self.project/'user.tmp'; unrelated.write_bytes(b'keep')
        for function in ('fsync','replace'):
            with mock.patch.object(setup_auth.os,function,side_effect=OSError('injected failure')):
                with self.assertRaises(OSError): self.prepare(True)
            self.assertEqual(self.dest.read_bytes(),old)
            self.assertEqual(list(self.project.glob('m3-auth-*.tmp')),[])
            self.assertEqual(unrelated.read_bytes(),b'keep'); self.assertEqual(self.marker.read_bytes(),b'1')
    def test_short_write_is_not_published(self):
        old=self.prepare(); fdopen=setup_auth.os.fdopen
        class Short:
            def __init__(self,fd): self.f=fdopen(fd,'wb')
            def __enter__(self): return self
            def __exit__(self,*args): self.f.close()
            def write(self,data): return self.f.write(data[:-1])
        with mock.patch.object(setup_auth.os,'fdopen',side_effect=lambda fd,mode:Short(fd)):
            with self.assertRaises(OSError): self.prepare(True)
        self.assertEqual(self.dest.read_bytes(),old); self.assertFalse(list(self.project.glob('m3-auth-*.tmp')))
    def test_random_failure_before_any_write(self):
        with mock.patch.object(setup_auth.secrets,'token_bytes',side_effect=lambda n:bytes(n)):
            with self.assertRaises(ValueError): self.prepare()
        self.assertFalse(self.dest.exists())
    def test_config_and_password_validation_do_not_echo(self):
        for password in (b'',b'a'*7,b'a'*64,b'a'*7+b'\0',b'a'*7+b'\xff'):
            with self.assertRaises(ValueError): setup_auth.make_material(b'IEEE',password)
        original=self.config.read_text()
        for bad in (original+'password=PRIVATE\n',original.replace('49454545',''),original.replace('sd:/ftp/','sd:/'),original+'schema=m3-preflight-v1\n',original+'x'*513):
            self.config.write_text(bad)
            with self.assertRaises(ValueError) as cm: self.prepare()
            self.assertNotIn('PRIVATE',str(cm.exception)); self.assertFalse(self.dest.exists())
    def test_symlink_and_wrong_destination(self):
        outside=self.work/'outside'; outside.write_bytes(b'untouched')
        self.dest.symlink_to(outside)
        with self.assertRaises(ValueError): self.prepare(True)
        self.assertEqual(outside.read_bytes(),b'untouched')
        with self.assertRaises(ValueError): setup_auth.prepare(self.work,b'password')
    def test_unicode_error_and_tty_rejection_are_secret_free(self):
        stderr=io.StringIO()
        secret='hidden\N{LATIN SMALL LETTER E WITH ACUTE}pass'
        with mock.patch('sys.argv',['setup_auth.py','--sd-root',str(self.sd)]), mock.patch('sys.stdin.isatty',return_value=True), mock.patch('getpass.getpass',return_value=secret),contextlib.redirect_stderr(stderr):
            with self.assertRaises(SystemExit) as cm: setup_auth.main()
        self.assertEqual(cm.exception.code,1); self.assertNotIn(secret,stderr.getvalue())
        self.assertNotIn('\\xe9',stderr.getvalue()); self.assertFalse(self.dest.exists())
        with mock.patch('sys.argv',['setup_auth.py','--sd-root',str(self.sd)]),mock.patch('sys.stdin.isatty',return_value=False),mock.patch('getpass.getpass') as prompt,contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit): setup_auth.main()
            prompt.assert_not_called()
    def test_tf_psa_snapshot_hashes(self):
        import json
        index=json.loads((ROOT/'libraries/tf-psa-crypto.upstream.json').read_text())
        self.assertEqual(index['license_choice'],'Apache-2.0')
        for name,digest in index['files'].items():
            self.assertEqual(hashlib.sha256((ROOT/'libraries/tf-psa-crypto'/name).read_bytes()).hexdigest(),digest)
    def test_target_parser_accepts_python_generated_material(self):
        self.prepare()
        subprocess.run([str(ROOT/'build/host/test-credentials'),str(self.dest)],check=True,capture_output=True)
    def test_no_echo_fallback_when_terminal_cannot_hide_input(self):
        import warnings
        def unavailable(*args): warnings.warn('echo unavailable',setup_auth.getpass.GetPassWarning)
        stderr=io.StringIO()
        with mock.patch('sys.argv',['setup_auth.py','--sd-root',str(self.sd)]), mock.patch('sys.stdin.isatty',return_value=True),mock.patch('getpass.getpass',side_effect=unavailable),contextlib.redirect_stderr(stderr):
            with self.assertRaises(SystemExit) as cm: setup_auth.main()
        self.assertEqual(cm.exception.code,1)
        self.assertIn('Hidden terminal input unavailable',stderr.getvalue())
        self.assertFalse(self.dest.exists())
    def test_plaintext_mode_and_explicit_key_selection(self):
        output=io.StringIO()
        with contextlib.redirect_stdout(output): setup_auth.prepare(self.sd,b'password',plaintext=True)
        self.assertNotIn('password',output.getvalue()); self.assertNotIn('IEEE',output.getvalue())
        data=self.dest.read_bytes(); text=self.project/'m3-psk.txt'
        self.assertTrue(setup_auth.check_existing(data)); self.assertEqual(data[11],2)
        self.assertEqual(data[60:92],bytes(32)); self.assertEqual(text.read_bytes(),b'password')
        subprocess.run([str(ROOT/'build/host/test-credentials'),str(self.dest)],check=True,capture_output=True)
        text.write_bytes(b'password\r\n'); before=text.stat().st_mtime_ns
        with contextlib.redirect_stdout(io.StringIO()): setup_auth.prepare(self.sd,b'password',renew=True,plaintext=True)
        self.assertEqual(text.read_bytes(),b'password\r\n'); self.assertEqual(text.stat().st_mtime_ns,before)
        self.assertNotEqual(self.dest.read_bytes()[12:28],data[12:28])
        # Mode1 never consumes or deletes a leftover plaintext file.
        with contextlib.redirect_stdout(io.StringIO()): setup_auth.prepare(self.sd,b'password',renew=True)
        self.assertEqual(self.dest.read_bytes()[11],1); self.assertEqual(text.read_bytes(),b'password\r\n')
        self.assertEqual(self.marker.read_bytes(),b'1')
    def test_plaintext_failure_preserves_old_auth_and_other_files(self):
        old=self.prepare(); text=self.project/'m3-psk.txt'
        for function in ('fsync','replace'):
            with mock.patch.object(setup_auth.os,function,side_effect=OSError('injected failure')):
                with self.assertRaises(OSError): setup_auth.prepare(self.sd,b'password',renew=True,plaintext=True)
            self.assertEqual(self.dest.read_bytes(),old); self.assertFalse(text.exists())
        for bad in (b'different password',b'x'*66,b'password\n\n',b'password\0',b'password\r'):
            text.write_bytes(bad)
            with self.assertRaises(ValueError): setup_auth.prepare(self.sd,b'password',renew=True,plaintext=True)
            self.assertEqual(text.read_bytes(),bad); self.assertEqual(self.dest.read_bytes(),old)
        text.unlink(); outside=self.work/'private-outside'; outside.write_bytes(b'keep')
        text.symlink_to(outside)
        with self.assertRaises(ValueError): setup_auth.prepare(self.sd,b'password',renew=True,plaintext=True)
        self.assertEqual(outside.read_bytes(),b'keep'); self.assertEqual(self.dest.read_bytes(),old)
    def test_firm_pbkdf2_matches_hashlib_across_input_limits(self):
        cases=[(b'IEEE',b'password'),(b's',b'12345678'),(bytes(range(32)),b'x'*63),
               (b'a'*32,b' leading and trailing spaces '),(b'test network',b'*! $8?[]~')]
        for ssid,password in cases:
            fixture=self.work/'public-derivation-fixture.bin'
            fixture.write_bytes(bytes((len(ssid),len(password)))+ssid+password)
            got=subprocess.check_output([str(ROOT/'build/host/test-credentials'),'--derive-public-fixture',str(fixture)])
            self.assertEqual(got,hashlib.pbkdf2_hmac('sha1',password,ssid,4096,32))
    def test_plaintext_short_write_does_not_publish_or_damage_original(self):
        old=self.prepare(); fdopen=setup_auth.os.fdopen
        class Short:
            def __init__(self,fd): self.f=fdopen(fd,'wb')
            def __enter__(self): return self
            def __exit__(self,*args): self.f.close()
            def write(self,data): return self.f.write(data[:-1])
        with mock.patch.object(setup_auth.os,'fdopen',side_effect=lambda fd,mode:Short(fd)):
            with self.assertRaises(OSError): setup_auth.prepare(self.sd,b'password',renew=True,plaintext=True)
        self.assertEqual(self.dest.read_bytes(),old); self.assertFalse((self.project/'m3-psk.txt').exists())
