import concurrent.futures
import contextlib
import ftplib
import hashlib
import io
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time
import unittest
from build import ROOT

class FtpReadProtocolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work=Path(tempfile.mkdtemp(prefix='m4-protocol-',dir=ROOT/'build/host'))
        cls.root=cls.work/'export';cls.root.mkdir()
        cls.small=bytes(range(256))*16+b'nonaligned'
        (cls.root/'empty.bin').write_bytes(b'')
        (cls.root/'small file.bin').write_bytes(cls.small)
        (cls.root/'folder with spaces').mkdir()
        for i in range(128): (cls.root/'folder with spaces'/('item %03d.txt'%i)).write_bytes(str(i).encode())
        cls.block=bytes((i*73+19)&255 for i in range(65536))
        with (cls.root/'large.bin').open('wb') as f:
            for _ in range(512): f.write(cls.block)
        cls.large_hash=hashlib.sha256(cls.block*512).hexdigest()
        (cls.work/'outside-secret').write_bytes(b'outside sentinel')
        (cls.root/'escape').symlink_to(cls.work,target_is_directory=True)
        (cls.root/'link').symlink_to(cls.work/'outside-secret')
        cls.stderr=(cls.work/'adapter.stderr').open('w+')
        cls.server=subprocess.Popen([str(ROOT/'build/host/ftp-posix'),str(cls.root),'4'],stdout=subprocess.PIPE,stderr=cls.stderr,text=True)
        line=cls.server.stdout.readline()
        if not line: raise RuntimeError('Loopback adapter failed to bind/start; run host tests with localhost permissions')
        cls.port=int(line)
    @classmethod
    def tearDownClass(cls):
        cls.server.terminate();code=cls.server.wait(timeout=10);cls.server.stdout.close()
        cls.stderr.seek(0);error=cls.stderr.read();cls.stderr.close()
        if code!=0 or 'ERROR:' in error or 'runtime error:' in error: raise AssertionError(error)
    def connect(self,login=True):
        f=ftplib.FTP();f.connect('127.0.0.1',self.port,timeout=10)
        if login: f.login('tester','test-only-password')
        self.addCleanup(f.close);return f
    def get(self,f,name):
        digest=hashlib.sha256();size=0
        def accept(b):
            nonlocal size
            size+=len(b);digest.update(b)
        self.assertTrue(f.retrbinary('RETR '+name,accept).startswith('226'))
        return size,digest.hexdigest()
    def test_binary_sizes_directory_spaces_and_fat_paths(self):
        f=self.connect();self.assertEqual(f.pwd(),'/')
        self.assertIn('small file.bin',f.nlst())
        lines=[];f.retrlines('LIST',lines.append);self.assertTrue(any('small file.bin' in x for x in lines))
        self.assertEqual(self.get(f,'empty.bin'),(0,hashlib.sha256(b'').hexdigest()))
        self.assertEqual(self.get(f,'small file.bin'),(len(self.small),hashlib.sha256(self.small).hexdigest()))
        self.assertEqual(f.size('small file.bin'),len(self.small))
        f.cwd('folder with spaces');self.assertEqual(len(f.nlst()),128);f.cwd('..');f.voidcmd('TYPE I')
        for path in ('../outside-secret','/../outside-secret','sdmc:/3ds/firmftp/m3-psk.txt','/.. /outside-secret','/..\\outside-secret','/escape/outside-secret','/link','/folder with spaces./item 001.txt'):
            with self.subTest(path=path),self.assertRaisesRegex(ftplib.error_perm, '^550'): f.sendcmd('SIZE '+path)
        self.assertTrue(f.sendcmd('NOOP').startswith('200'));f.quit()
    def test_single_file_listing_and_readonly_permissions(self):
        f=self.connect()
        rows=[];f.retrlines('LIST small file.bin',rows.append)
        self.assertEqual(len(rows),1)
        self.assertTrue(rows[0].startswith('-r--r--r-- '))
        self.assertTrue(rows[0].endswith(' small file.bin'))
        self.assertEqual(int(rows[0].split()[4]),len(self.small))
        self.assertEqual(f.nlst('small file.bin'),['small file.bin'])
        rows=[];f.retrlines('LIST',rows.append)
        self.assertTrue(any(row.startswith('dr-xr-xr-x ') and row.endswith(' folder with spaces') for row in rows))
        for command in ('LIST missing.bin','MLSD small file.bin','LIST escape/outside-secret'):
            with self.assertRaisesRegex(ftplib.error_perm,'^550'):f.retrlines(command)
            self.assertTrue(f.voidcmd('NOOP').startswith('200'))
        f.quit()
    def test_unauthenticated_wrong_login_and_unsupported_features(self):
        f=self.connect(False)
        for cmd in ('PASV','EPSV','LIST','RETR small file.bin','SIZE small file.bin','CWD /','PWD','STOR upload'):
            with self.assertRaises(ftplib.error_perm): f.sendcmd(cmd)
        for _ in range(3):
            self.assertTrue(f.sendcmd('USER tester').startswith('331'))
            with self.assertRaises(ftplib.error_perm): f.sendcmd('PASS invalid')
        f.close();f=self.connect()
        for cmd in ('PORT 127,0,0,1,10,10','EPRT |1|127.0.0.1|5000|','AUTH TLS','STOR anything','MFMT 20240229235958 small file.bin','DELE small file.bin','RNFR small file.bin','SITE EXEC whoami'):
            with self.assertRaises(ftplib.error_perm): f.sendcmd(cmd)
        f.sendcmd('TYPE A')
        with self.assertRaisesRegex(ftplib.error_perm,'^550'): f.sendcmd('SIZE small file.bin')
        f.quit();self.assertEqual((self.work/'outside-secret').read_bytes(),b'outside sentinel')
    def test_epsv_command_before_data_and_literal_percent(self):
        f=self.connect();f.sendcmd('TYPE I');response=f.sendcmd('EPSV 1');port=int(response.split('|')[3])
        self.assertTrue(f.sendcmd('RETR small file.bin').startswith('150'))
        with socket.create_connection(('127.0.0.1',port),timeout=10) as d:
            data=b''
            while True:
                b=d.recv(8192)
                if not b: break
                data+=b
        self.assertEqual(data,self.small);self.assertTrue(f.voidresp().startswith('226'))
        with self.assertRaises(ftplib.error_perm): f.sendcmd('SIZE %2e%2e/outside-secret')
        f.quit()
    def test_concurrent_large_downloads_and_session_limit(self):
        fs=[self.connect() for _ in range(4)]
        excess=ftplib.FTP()
        try:
            with self.assertRaises(ftplib.error_temp): excess.connect('127.0.0.1',self.port,timeout=5)
        finally: excess.close()
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            jobs=[pool.submit(self.get,fs[0],'large.bin')]+[pool.submit(self.get,f,'small file.bin') for f in fs[1:]]
            self.assertEqual(jobs[0].result(timeout=90),(32*1024*1024,self.large_hash))
            for job in jobs[1:]: self.assertEqual(job.result(),(len(self.small),hashlib.sha256(self.small).hexdigest()))
        for f in fs: f.quit()
    def test_abort_control_loss_and_reconnect(self):
        f=self.connect();f.sendcmd('TYPE I');host,port=f.makepasv();d=socket.create_connection((host,port),timeout=10)
        f.sendcmd('RETR large.bin');self.assertTrue(d.recv(1024));f.putcmd('ABOR')
        with self.assertRaises(ftplib.error_temp): f.getresp()
        self.assertTrue(f.getresp().startswith('226'));d.close();self.assertTrue(f.sendcmd('NOOP').startswith('200'))
        host,port=f.makepasv();d=socket.create_connection((host,port),timeout=10);f.sendcmd('RETR large.bin');f.close();d.close()
        time.sleep(.05);g=self.connect();self.assertEqual(self.get(g,'small file.bin')[0],len(self.small));g.quit()
    def test_stream_fragmentation_pipeline_and_invalid_bytes(self):
        f=self.connect(False);f.sock.sendall(b'USER tester\r');time.sleep(.005);f.sock.sendall(b'\nPASS test-only-password\r\nPWD\r\n')
        self.assertTrue(f.getresp().startswith('331'));self.assertTrue(f.getresp().startswith('230'));self.assertTrue(f.getresp().startswith('257'));f.quit()
        f=self.connect();f.sock.sendall(b'NOOP\nTYPE l 8\nMODE s\nSTRU f\nALLO 100\nXPWD\n')
        for code in ('200','200','200','200','202','257'): self.assertTrue(f.getresp().startswith(code))
        self.assertTrue(f.sendcmd('XCWD folder with spaces').startswith('250'))
        self.assertTrue(f.sendcmd('XCUP').startswith('250'));self.assertEqual(f.pwd(),'/');f.quit()
        for bad in (b'NOOP\x00\r\n',b'NOOP\rX',b'A'*2048+b'\r\n',b'\xff\xff\r\n'):
            f=self.connect(False);f.sock.sendall(bad)
            with self.assertRaises(ftplib.error_perm): f.getresp()
            f.close()
    def test_telnet_abort_same_control_and_orderly_quit(self):
        f=self.connect();f.sendcmd('TYPE I');host,port=f.makepasv();d=socket.create_connection((host,port),timeout=10)
        f.sendcmd('RETR large.bin');self.assertTrue(d.recv(1024))
        for part in (b'\xff',b'\xf4\xff',b'\xf2AB',b'OR\r',b'\n'): f.sock.sendall(part)
        with self.assertRaisesRegex(ftplib.error_temp,'^426'): f.getresp()
        self.assertTrue(f.getresp().startswith('226'));d.close()
        self.assertTrue(f.sendcmd('NOOP').startswith('200'))
        host,port=f.makepasv();d=socket.create_connection((host,port),timeout=10)
        f.sock.sendall(b'RETR small file.bin\r\nQUIT\r\n')
        self.assertTrue(f.getresp().startswith('150'))
        data=b''
        while chunk:=d.recv(8192): data+=chunk
        d.close();self.assertEqual(data,self.small)
        self.assertTrue(f.getresp().startswith('226'));self.assertTrue(f.getresp().startswith('221'));f.close()
    def test_independent_curl_epsv_listing_and_download(self):
        curl=shutil.which('curl');self.assertIsNotNone(curl,'curl is required for independent FTP coverage')
        # Public test credentials only. Hardware client uses a private stdin config.
        base=[curl,'--silent','--show-error','--fail','--max-time','20','--user','tester:test-only-password']
        url='ftp://127.0.0.1:%d/'%self.port
        result=subprocess.check_output(base+[url+'small%20file.bin'])
        self.assertEqual(result,self.small)
        listing=subprocess.check_output(base+['--list-only',url+'folder%20with%20spaces/'])
        self.assertEqual(len(listing.splitlines()),128)
    def test_operator_fixture_and_client_end_to_end(self):
        import ftp_fixtures,ftp_read_client
        from unittest.mock import patch
        sd=self.work/'fake-sd';(sd/'luma/payloads').mkdir(parents=True);(sd/'ftp').mkdir()
        # Use the running actual-core server export as the fixture destination.
        (self.root/'luma/payloads').mkdir(parents=True,exist_ok=True)
        (self.root/'ftp').mkdir(exist_ok=True)
        m=ftp_fixtures.make(self.root,self.work/'operator-originals')
        # The fixture helper targets ftp/; the adapter already exports root.
        fixture=self.root/'ftp'/m['directory'];fixture.rename(self.root/m['directory'])
        self.assertEqual(len(m['files']),133)
        self.assertEqual(ftp_read_client.read_manifest(self.work/'operator-originals/manifest.json'),m)
        with contextlib.redirect_stdout(io.StringIO()):
            result=ftp_read_client.check('127.0.0.1',self.port,'tester','test-only-password',m)
        self.assertEqual(result['result'],'PASS',result)
        self.assertTrue(result['transfer_progress']['large32.bin']['sha256_verified'])
        self.assertEqual(result['transfer_progress']['large32.bin']['received_bytes'],32*1024*1024)
        # Fail one actual FTP transfer after the smaller parallel file completes.
        # The report must retain the small file and distinguish partial bytes
        # from verified hashes without publishing exception details.
        import threading
        completed=threading.Event();real_retrbinary=ftp_read_client.ftplib.FTP.retrbinary
        def interrupted(ftp,command,callback,blocksize=8192,rest=None):
            name=command.rsplit('/',1)[-1]
            if name=='large32.bin':
                def fail_after_bytes(data):
                    callback(data)
                    if not completed.wait(10):raise ftp_read_client.CheckFailed('small fixture stalled')
                    raise ftp_read_client.CheckFailed('private-network-detail must not enter report')
                return real_retrbinary(ftp,command,fail_after_bytes,blocksize,rest)
            answer=real_retrbinary(ftp,command,callback,blocksize,rest)
            if name=='concurrent.bin':completed.set()
            return answer
        with patch.object(ftp_read_client.ftplib.FTP,'retrbinary',interrupted), patch.object(ftp_read_client,'mtu_probe',return_value='PASS'), contextlib.redirect_stdout(io.StringIO()):
            failed=ftp_read_client.check('127.0.0.1',self.port,'tester','test-only-password',m,test_id='M4-003')
        self.assertEqual(failed['result'],'FAIL')
        self.assertIn(failed['failure'],('CheckFailed','error_temp'))
        self.assertTrue(any(f['path']=='concurrent.bin' for f in failed['files']),failed)
        self.assertGreater(failed['transfer_progress']['large32.bin']['received_bytes'],0)
        self.assertFalse(failed['transfer_progress']['large32.bin']['sha256_verified'])
        self.assertNotIn('private-network-detail',str(failed))
        self.assertNotIn('test-only-password',str(result));self.assertNotIn('127.0.0.1',str(result))
        with self.assertRaises(ValueError):ftp_fixtures.make(self.root,self.work/'operator-originals')
        before=list((self.root/'ftp').iterdir())
        with patch.object(ftp_fixtures.secrets,'token_hex',return_value='0123456789ab'):
            (self.root/'ftp/ftp-read-fixtures-0123456789ab').mkdir()
            with self.assertRaises(ValueError):ftp_fixtures.make(self.root,self.work/'collision')
        self.assertFalse((self.work/'collision').exists())
