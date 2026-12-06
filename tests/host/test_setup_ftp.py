import contextlib
import io
import json
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
import setup_ftp
import ftp_read_client
from build import ROOT
class FtpSetupTests(unittest.TestCase):
    def setUp(self):
        self.root=Path(tempfile.mkdtemp(prefix='m4-setup-',dir=ROOT/'build/host'))
        (self.root/'luma/payloads').mkdir(parents=True);(self.root/'3ds/firmftp').mkdir(parents=True);(self.root/'ftp').mkdir()
        self.dest=self.root/'3ds/firmftp/m4.ini'
    def test_hidden_private_create_preserve_failure_and_symlink(self):
        setup_ftp.prepare(self.root,'tester','test-password',4);original=self.dest.read_bytes()
        setup_ftp.prepare(self.root,'tester','test-password',4)
        with self.assertRaises(ValueError):setup_ftp.prepare(self.root,'tester','different',4)
        self.assertEqual(self.dest.read_bytes(),original)
        self.dest.unlink()
        with patch.object(setup_ftp.os,'fsync',side_effect=OSError('injected')):
            with self.assertRaises(OSError):setup_ftp.prepare(self.root,'tester','test-password',4)
        self.assertFalse(self.dest.exists())
        outside=self.root/'outside';outside.write_bytes(b'preserve');self.dest.symlink_to(outside)
        with self.assertRaises(ValueError):setup_ftp.prepare(self.root,'tester','test-password',4)
        self.assertEqual(outside.read_bytes(),b'preserve')
    def test_target_and_host_validation_match(self):
        base=setup_ftp.DEFAULTS.replace('username=\n','username=tester\n').replace('password=\n','password=test-password\n').encode()
        cases=[base,base.replace(b'mode=ftp',b'mode=memory'),base+b'username=duplicate\n',base.replace(b'sd:/ftp/',b'sd:/'),base.replace(b'tester',b'x:y'),base.replace(b'test-password',b'xx\x00xx'),b'',b'x'*513]
        for setting in (b'0',b'1',b'2',b'',b'01',b'-1'):
            cases.append(base.replace(b'allow_writes=0',b'allow_writes='+setting))
        cases += [base.replace(b'allow_writes=0\n',b''),base+b'allow_writes=1\n']
        for n in (0,1,4,32,33,65535,65536):cases.append(base.replace(b'max_sessions=4',b'max_sessions='+str(n).encode()))
        for port in (b'0',b'1',b'21',b'2121',b'1023',b'1024',b'65535',b'65536',b'00002121',b'00000',b'-1'):
            cases.append(base.replace(b'port=21',b'port='+port))
        for raw in cases:
            try:setup_ftp.parse(raw,configurable_root=True);valid=True
            except ValueError as e:valid=False;self.assertNotIn('test-password',str(e))
            result=subprocess.check_output([str(ROOT/'build/host/test-ftp'),'--parse-public-fixture'],input=raw)
            self.assertEqual(result,b'\0' if valid else b'\1')
    def test_public_template_and_private_input_exclusion(self):
        import build
        self.assertEqual((ROOT/'config/legacy/ftp.ini').read_text(),setup_ftp.DEFAULTS)
        setup_ftp.parse(setup_ftp.DEFAULTS.encode(),public=True)
        with self.assertRaises(ValueError):setup_ftp.parse(setup_ftp.DEFAULTS.replace('password=','password=secret').encode(),public=True)
        (self.root/'source').mkdir();(self.root/'source/m4.ini').write_text('private sentinel')
        with patch.object(build,'ROOT',self.root),self.assertRaisesRegex(RuntimeError,'Private console inputs'):build.source_files()
    def test_client_failure_is_sanitized_and_manifest_is_bounded(self):
        with patch.object(ftp_read_client.ftplib.FTP,'connect',side_effect=OSError('private address/password')):
            result=ftp_read_client.check('192.0.2.1',2121,'private','private',{'directory':'m4-fixtures-0123456789ab','files':[]})
        self.assertEqual(result['result'],'FAIL');self.assertNotIn('private',json.dumps(result))
        p=self.root/'manifest.json'
        for bad in ([],{}, {'schema':'firmftp-m4-fixtures-v1','directory':'../escape','files':[]}):
            p.write_text(json.dumps(bad))
            with self.assertRaises(ValueError):ftp_read_client.read_manifest(p)
