"""Real sockets and the actual C FTP core; writes confined to disposable fixtures."""
import concurrent.futures
import ftplib
import hashlib
import io
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time
import unittest
from build import ROOT

class UploadProtocol(unittest.TestCase):
    def setUp(self):
        self.work=Path(tempfile.mkdtemp(prefix='m5-upload-',dir=ROOT/'build/host'))
        self.root=self.work/'export';self.root.mkdir();(self.root/'folder with spaces').mkdir()
        (self.root/'sentinel.bin').write_bytes(b'preserve existing file')
        (self.root/'F0000001.TMP').write_bytes(b'not owned')
        (self.work/'outside').write_bytes(b'outside sentinel')
        (self.root/'escape').symlink_to(self.work,target_is_directory=True)
        self.err=(self.work/'adapter.stderr').open('w+')
        self.server=subprocess.Popen([str(ROOT/'build/host/ftp-posix'),str(self.root),'4','locked' if self._testMethodName=='test_locked_client_gate' else 'unlocked'],stdout=subprocess.PIPE,stderr=self.err,text=True)
        self.port=int(self.server.stdout.readline())
    def tearDown(self):
        self.server.terminate();code=self.server.wait(timeout=10);self.server.stdout.close()
        self.err.seek(0);error=self.err.read();self.err.close()
        self.assertEqual(code,0,error);self.assertNotIn('runtime error:',error);self.assertNotIn('ERROR:',error)
        self.assertEqual((self.root/'sentinel.bin').read_bytes(),b'preserve existing file')
        self.assertEqual((self.work/'outside').read_bytes(),b'outside sentinel')
        self.assertEqual((self.root/'F0000001.TMP').read_bytes(),b'not owned')
    def connect(self):
        f=ftplib.FTP();f.connect('127.0.0.1',self.port,timeout=10);f.login('tester','test-only-password');self.addCleanup(f.close);return f
    def test_operator_ascii_client(self):
        from ftp_ascii_client import check
        result=check('127.0.0.1',self.port,'tester','test-only-password')
        self.assertEqual(result['result'],'PASS',result)
        self.assertEqual(len(result['checks']),6)
        self.assertFalse((self.root/result['directory']).exists())
        for private in ('127.0.0.1','test-only-password'):
            self.assertNotIn(private,str(result))
    def test_operator_listing_client(self):
        from ftp_listing_client import check
        result=check('127.0.0.1',self.port,'tester','test-only-password')
        self.assertEqual(result['result'],'PASS',result)
        self.assertFalse((self.root/result['directory']).exists())
    def test_operator_control_compatibility_client(self):
        from ftp_interop_client import check
        result=check('127.0.0.1',self.port,'tester','test-only-password')
        self.assertEqual(result['result'],'PASS',result)
        self.assertEqual(len(result['checks']),6)
        self.assertFalse((self.root/result['directory']).exists())
        serialized=str(result)
        for private in ('127.0.0.1','test-only-password'): self.assertNotIn(private,serialized)
    def test_sizes_binary_and_concurrent_roundtrips(self):
        def run(i,n):
            f=self.connect();data=bytes((j*73+19)&255 for j in range(n));name='folder with spaces/upload %d.bin'%i
            self.assertTrue(f.storbinary('STOR '+name,io.BytesIO(data)).startswith('226'))
            out=bytearray();f.retrbinary('RETR '+name,out.extend)
            self.assertEqual(hashlib.sha256(out).digest(),hashlib.sha256(data).digest());self.assertEqual(len(out),n);f.quit()
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            list(pool.map(lambda t:run(*t),enumerate((0,17,1025,1024*1024+3))))
        self.assertEqual(list(self.root.glob('F*.TMP')),[self.root/'F0000001.TMP'])
    def test_confinement_and_temporary_visibility(self):
        f=self.connect()
        for name in ('../outside','escape/new.bin','F0000001.TMP','f0000001.tmp','/folder with spaces./new'):
            with self.subTest(name=name),self.assertRaises(ftplib.error_perm):f.storbinary('STOR '+name,io.BytesIO(b'bad'))
        self.assertNotIn('F0000001.TMP',f.nlst())
        with self.assertRaises(ftplib.error_perm):f.sendcmd('SIZE F0000001.TMP')
        f.voidcmd('TYPE A')
        with f.transfercmd('STOR ascii') as d: d.sendall(b'text\r\n')
        self.assertTrue(f.voidresp().startswith('226'))
        self.assertEqual((self.root/'ascii').read_bytes(),b'text\n')
    def test_append_and_server_hash(self):
        f=self.connect();f.voidcmd('TYPE I')
        first=bytes((i*7+1)&255 for i in range(3000));second=bytes((i*13+5)&255 for i in range(2049))
        # APPE creates a missing file, then adds after all existing bytes. A
        # preceding REST token is consumed without moving the append point.
        self.assertTrue(f.storbinary('APPE appended.bin',io.BytesIO(first)).startswith('226'))
        self.assertTrue(f.sendcmd('REST 5').startswith('350'))
        self.assertTrue(f.storbinary('APPE appended.bin',io.BytesIO(second)).startswith('226'))
        self.assertEqual((self.root/'appended.bin').read_bytes(),first+second)
        self.assertEqual(list(self.root.glob('F*.TMP')),[self.root/'F0000001.TMP'])
        digest=hashlib.sha256(first+second).hexdigest()
        self.assertEqual(f.sendcmd('XSHA256 appended.bin'),'250 '+digest)
        self.assertEqual(f.sendcmd('HASH appended.bin'),'213 SHA-256 0-%d %s /appended.bin'%(len(first+second)-1,digest))
        # The digest describes stored bytes whatever TYPE is selected.
        f.voidcmd('TYPE A');self.assertEqual(f.sendcmd('xsha256 /appended.bin'),'250 '+digest)
        with f.transfercmd('APPE appended.bin') as d: d.sendall(b'tail\r\n')
        self.assertTrue(f.voidresp().startswith('226'))
        self.assertEqual((self.root/'appended.bin').read_bytes(),first+second+b'tail\n')
        (self.root/'empty.bin').write_bytes(b'')
        self.assertEqual(f.sendcmd('HASH empty.bin'),'213 SHA-256 0-0 '+hashlib.sha256(b'').hexdigest()+' /empty.bin')
        for name in ('missing.bin','folder with spaces','../outside','F0000001.TMP'):
            with self.subTest(name=name),self.assertRaises(ftplib.error_perm):f.sendcmd('HASH '+name)
        with self.assertRaises(ftplib.error_perm):f.storbinary('APPE folder with spaces',io.BytesIO(b'bad'))
        features=f.sendcmd('FEAT')
        self.assertIn('\n HASH SHA-256*;',features);self.assertIn('\n XSHA256',features)
        self.assertEqual(f.sendcmd('OPTS HASH'),'200 SHA-256')
        with self.assertRaises(ftplib.error_perm):f.sendcmd('OPTS HASH MD5')
        # Hashing a megabyte shares storage with a concurrent download.
        large=bytes((i*31+7)&255 for i in range(1024*1024+3));(self.root/'large.bin').write_bytes(large)
        g=self.connect();out=bytearray()
        with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
            hashing=pool.submit(f.sendcmd,'XSHA256 large.bin')
            g.retrbinary('RETR large.bin',out.extend)
            self.assertEqual(hashing.result(timeout=60),'250 '+hashlib.sha256(large).hexdigest())
        self.assertEqual(bytes(out),large)
    def test_throughput_client(self):
        from throughput_client import run
        result=run('127.0.0.1',self.port,'tester','test-only-password',size=96*1024,rounds=2,streams=2,label='host loopback')
        self.assertEqual(result['result'],'PASS',result)
        self.assertEqual(result['cleanup'],'complete')
        self.assertTrue(result['server_hash'])
        self.assertFalse((self.root/result['directory']).exists())
        self.assertEqual(sorted(result['summary']),['download','hash','upload'])
        for phase in ('upload','hash','download'):
            self.assertEqual(result['summary'][phase]['samples'],2)
            self.assertGreater(result['summary'][phase]['median_bytes_per_second'],0)
            for entry in result['rounds']:
                self.assertEqual(len(entry[phase]['streams']),2)
                self.assertEqual(sum(s['bytes'] for s in entry[phase]['streams']),2*96*1024)
        serialized=str(result)
        for private in ('127.0.0.1','test-only-password','tester'):self.assertNotIn(private,serialized)
        # Read-only mode measures an existing file and writes nothing.
        existing=bytes((i*11+3)&255 for i in range(70000));(self.root/'existing.bin').write_bytes(existing)
        before=sorted(p.name for p in self.root.iterdir())
        result=run('127.0.0.1',self.port,'tester','test-only-password',rounds=2,mode='download',remote_file='/existing.bin')
        self.assertEqual(result['result'],'PASS',result)
        self.assertEqual(result['parameters']['bytes'],len(existing))
        self.assertEqual(sorted(result['summary']),['download','hash'])
        self.assertNotIn('directory',result)
        self.assertEqual(sorted(p.name for p in self.root.iterdir()),before)
        # A failure names its stage, keeps private text out and still cleans up.
        result=run('127.0.0.1',self.port,'tester','wrong-password',size=96*1024,rounds=1)
        self.assertEqual((result['result'],result['failed_stage']),('FAIL','connect'))
        self.assertNotIn('wrong-password',str(result))
        result=run('127.0.0.1',self.port,'tester','test-only-password',rounds=1,mode='download',remote_file='/missing.bin')
        self.assertEqual((result['result'],result['cleanup']),('FAIL','complete'))
        for arguments in (dict(size=1),dict(size=65*1024*1024),dict(streams=5),dict(rounds=0),
                          dict(size=64*1024*1024,streams=4),dict(mode='sideways'),
                          dict(remote_file='/existing.bin'),dict(mode='download',remote_file='relative.bin'),
                          dict(mode='download',remote_file='/a/../b'),dict(label='line\nbreak')):
            with self.subTest(arguments=arguments),self.assertRaises(ValueError):
                run('127.0.0.1',self.port,'tester','test-only-password',**arguments)
    def test_same_destination_race(self):
        f=self.connect();g=self.connect();f.voidcmd('TYPE I');g.voidcmd('TYPE I')
        a=f.transfercmd('STOR race.bin');b=g.transfercmd('STOR race.bin')
        a.sendall(b'first');b.sendall(b'second');a.close();self.assertTrue(f.voidresp().startswith('226'));b.close()
        self.assertTrue(g.voidresp().startswith('226'))
        self.assertEqual((self.root/'race.bin').read_bytes(),b'second')
        self.assertTrue(g.voidcmd('NOOP').startswith('200'))
    def test_file_management(self):
        f=self.connect()
        self.assertTrue(f.mkd('managed dir').endswith('/managed dir'))
        f.cwd('managed dir');f.mkd('nested')
        f.storbinary('STOR file.bin',io.BytesIO(b'old'))
        f.storbinary('STOR file.bin',io.BytesIO(b'new contents'))
        data=bytearray();f.retrbinary('RETR file.bin',data.extend);self.assertEqual(data,b'new contents')
        f.rename('file.bin','nested/moved file.bin')
        with self.assertRaises(ftplib.error_perm):f.rmd('nested')
        with self.assertRaises(ftplib.error_perm):f.delete('nested')
        with self.assertRaises(ftplib.error_perm):f.rmd('nested/moved file.bin')
        f.rename('nested','renamed');f.delete('renamed/moved file.bin');f.rmd('renamed')
        f.cwd('/');f.rmd('managed dir')
        self.assertFalse((self.root/'managed dir').exists())
    def test_rename_sequence_and_confinement(self):
        f=self.connect();f.storbinary('STOR source',io.BytesIO(b'keep'))
        for command in ('RNTO target','RNFR /','MKD /','RMD /','DELE /','MKD ../outside','DELE F0000001.TMP','DELE B0000001.TMP','RNFR ../outside'):
            with self.subTest(command=command),self.assertRaises(ftplib.error_perm):f.sendcmd(command)
        self.assertTrue(f.sendcmd('RNFR source').startswith('350'));f.voidcmd('NOOP')
        with self.assertRaises(ftplib.error_perm):f.sendcmd('RNTO stale')
        self.assertTrue(f.sendcmd('RNFR source').startswith('350'))
        with self.assertRaises(ftplib.error_perm):f.sendcmd('RNTO sentinel.bin')
        with self.assertRaises(ftplib.error_perm):f.sendcmd('RNTO stale')
        self.assertEqual((self.root/'source').read_bytes(),b'keep')
        # A different control session cannot consume another's RNFR token.
        self.assertTrue(f.sendcmd('RNFR source').startswith('350'));g=self.connect()
        with self.assertRaises(ftplib.error_perm):g.sendcmd('RNTO stolen')
        self.assertTrue(f.sendcmd('RNTO target').startswith('250'))
        f.delete('target')
    def test_interrupted_replacement_preserves_original(self):
        f=self.connect();f.storbinary('STOR replacement',io.BytesIO(b'original'))
        d=f.transfercmd('STOR replacement');d.sendall(b'partial replacement')
        f.putcmd('ABOR');self.assertTrue(f.getline().startswith('426'));self.assertTrue(f.getline().startswith('226'));d.close()
        out=bytearray();f.retrbinary('RETR replacement',out.extend);self.assertEqual(out,b'original')
    def test_cancel_control_loss_and_reset(self):
        for kind in ('abort','control','reset'):
            f=self.connect();f.voidcmd('TYPE I');d=f.transfercmd('STOR '+kind+'.bin');d.sendall(b'partial'*500)
            if kind=='abort':
                f.putcmd('ABOR');self.assertTrue(f.getline().startswith('426'));self.assertTrue(f.getline().startswith('226'))
            elif kind=='control':f.close()
            else:d.setsockopt(socket.SOL_SOCKET,socket.SO_LINGER,struct.pack('ii',1,0))
            d.close();time.sleep(.1)
            self.assertFalse((self.root/(kind+'.bin')).exists())
        self.assertEqual(list(self.root.glob('F*.TMP')),[self.root/'F0000001.TMP'])

    def test_hardware_client_roundtrip_and_failure_report(self):
        import ftp_client
        from unittest.mock import patch
        import contextlib
        name='m5-fixtures-0123456789ab';target=self.root/name;target.mkdir()
        (target/'sentinel.bin').write_bytes(ftp_client.SENTINEL)
        m={'schema':'firmftp-m5-fixtures-v1','directory':name,'sentinel_sha256':hashlib.sha256(ftp_client.SENTINEL).hexdigest()}
        with contextlib.redirect_stdout(io.StringIO()):
            report=ftp_client.check('127.0.0.1',self.port,'tester','test-only-password',m,require_locked=False,soak_seconds=0.01)
        self.assertEqual(report['result'],'PASS',report)
        self.assertEqual(len(report['files']),6)
        self.assertGreaterEqual(report['soak']['seconds'],0.01)
        self.assertTrue(all('download_seconds' in f for f in report['files']))
        self.assertEqual(report['checks']['connection_churn'],'PASS')
        self.assertEqual(report['checks']['malformed_control'],'PASS')
        # Existing files can be checked with writes locked. Any accidental
        # upload here fails the test rather than relying on server refusal.
        with patch.object(ftp_client.ftplib.FTP,'storbinary',side_effect=AssertionError('Readback attempted STOR')),contextlib.redirect_stdout(io.StringIO()):
            readback=ftp_client.check('127.0.0.1',self.port,'tester','test-only-password',m,readback_only=True)
        self.assertEqual(readback['result'],'PASS',readback)
        self.assertEqual(readback['mode'],'readback_only')
        self.assertEqual(len(readback['files']),6)
        self.assertTrue(all(x['phase']=='complete' and x['download_verified'] for x in readback['transfer_attempts']))
        self.assertFalse(any('upload_seconds' in x for x in readback['files']))
        with patch.object(ftp_client.ftplib.FTP,'connect',side_effect=OSError('private secret')):
            report=ftp_client.check('192.0.2.1',2121,'private','secret',m)
        self.assertEqual(report['result'],'FAIL');self.assertNotIn('secret',str(report));self.assertNotIn('192.0.2.1',str(report))

    def test_client_preserves_upload_evidence_when_download_resets(self):
        import ftp_client
        import contextlib
        from unittest.mock import patch
        name='ftp-fixtures-0123456789ab';target=self.root/name;target.mkdir()
        (target/'sentinel.bin').write_bytes(ftp_client.SENTINEL)
        m={'directory':name,'sentinel_sha256':hashlib.sha256(ftp_client.SENTINEL).hexdigest()}
        original=ftplib.FTP.retrbinary
        def receive(f,cmd,*args,**kwargs):
            if cmd.endswith('/empty.bin'):raise ConnectionResetError('private address and secret')
            return original(f,cmd,*args,**kwargs)
        with patch.object(ftplib.FTP,'retrbinary',receive),contextlib.redirect_stdout(io.StringIO()):
            report=ftp_client.check('127.0.0.1',self.port,'tester','test-only-password',m,require_locked=False)
        self.assertEqual(report['result'],'FAIL');self.assertEqual(report['failure'],'ConnectionResetError')
        attempt=report['transfer_attempts'][0]
        self.assertEqual(attempt['phase'],'download');self.assertTrue(attempt['upload_completed'])
        self.assertEqual(attempt['download_received'],0);self.assertIn('upload_seconds',attempt)
        self.assertNotIn('secret',str(report));self.assertNotIn('private address',str(report))
        # A directory target refuses upload, preserving only the numeric code.
        (target/'empty.bin').unlink();(target/'empty.bin').mkdir()
        with contextlib.redirect_stdout(io.StringIO()):
            report=ftp_client.check('127.0.0.1',self.port,'tester','test-only-password',m,require_locked=False)
        attempt=report['transfer_attempts'][0]
        self.assertEqual(attempt['phase'],'upload');self.assertEqual(attempt['reply_code'],'550')
        self.assertNotIn('upload_completed',attempt)

    def test_readback_failure_reports_received_bytes_without_secrets(self):
        import ftp_client
        from unittest.mock import patch,MagicMock
        fake=MagicMock()
        def receive(cmd,callback,*args):
            callback(b'partial')
            raise ftplib.error_temp('426 private secret')
        fake.retrbinary.side_effect=receive
        with patch.object(ftp_client.ftplib,'FTP',return_value=fake):
            report=ftp_client.check('192.0.2.1',2121,'private','secret',{'directory':'ftp-fixtures-0123456789ab'},readback_only=True)
        fake.storbinary.assert_not_called();fake.close.assert_called_once()
        attempt=report['transfer_attempts'][0]
        self.assertEqual(attempt['path'],'large32.bin');self.assertEqual(attempt['phase'],'download')
        self.assertEqual(attempt['download_received'],7);self.assertEqual(attempt['reply_code'],'426')
        self.assertNotIn('secret',str(report));self.assertNotIn('192.0.2.1',str(report))

    def test_fixture_preparation_and_manifest_confinement(self):
        import ftp_client
        from unittest.mock import patch
        sd=self.work/'sd';(sd/'luma/payloads').mkdir(parents=True);(sd/'ftp').mkdir()
        host=self.work/'fixtures'
        m=ftp_client.prepare(sd,host);self.assertEqual(ftp_client.read_manifest(host/'manifest.json'),m)
        self.assertEqual((sd/'ftp'/m['directory']/'sentinel.bin').read_bytes(),ftp_client.SENTINEL)
        with self.assertRaises(ValueError):ftp_client.prepare(sd,host)
        with patch.object(ftp_client.secrets,'token_hex',return_value=m['directory'].split('-')[-1]),self.assertRaises(FileExistsError):ftp_client.prepare(sd,self.work/'collision')
        for value in ('sd:/','sd:/3ds/firmftp/','sd:/Shared files/Nested/'):
            from export_root import directory
            export=directory(sd,value);export.mkdir(parents=True,exist_ok=True)
            dest=self.work/('root-fixtures-'+str(len(list(self.work.iterdir()))))
            selected=ftp_client.prepare(sd,dest,value)
            self.assertEqual((export/selected['directory']/'sentinel.bin').read_bytes(),ftp_client.SENTINEL)
        with self.assertRaises(ValueError):ftp_client.prepare(sd,self.work/'missing','sd:/Missing/')
        p=host/'bad.json'
        for value in ('[]','{}','{"schema":"firmftp-m5-fixtures-v1","directory":"../outside"}'):
            p.write_text(value)
            with self.assertRaises(ValueError):ftp_client.read_manifest(p)

    def test_management_client(self):
        import file_management_client
        result=file_management_client.check('127.0.0.1',self.port,'tester','test-only-password',native_locks=False)
        self.assertEqual(result['result'],'PASS',result)
        self.assertFalse((self.root/result['directory']).exists())

    def test_locked_client_gate(self):
        import ftp_client
        from unittest.mock import patch,MagicMock
        f=self.connect()
        for cmd in ('MKD child','DELE sentinel.bin','RMD folder with spaces','RNFR sentinel.bin','RNTO target'):
            with self.subTest(cmd=cmd),self.assertRaises(ftplib.error_perm):f.sendcmd(cmd)
        f.close()
        m={'directory':'m5-fixtures-0123456789ab','sentinel_sha256':hashlib.sha256(ftp_client.SENTINEL).hexdigest()}
        def stop():raise ftp_client.CheckFailed('stop after lock verification')
        report=ftp_client.check('127.0.0.1',self.port,'tester','test-only-password',m,unlock=stop)
        self.assertEqual(report['checks']['locked_authorization'],'PASS')
        self.assertEqual(report['refusal_codes'],[{'stage':'locked_authorization','code':'550'}])
        fake=MagicMock();fake.__enter__.return_value=fake
        fake.storbinary.side_effect=ftplib.error_perm('502 Unsupported command')
        with patch.object(ftp_client.ftplib,'FTP',return_value=fake):
            report=ftp_client.check('192.0.2.1',2121,'private','private',m,unlock=stop)
        self.assertEqual(report['result'],'FAIL');self.assertEqual(report['refusal_codes'][0]['code'],'502')
        self.assertIn('displayed build ID',report['reason']);self.assertNotIn('private',str(report))

class ThroughputClientPacing(unittest.TestCase):
    """The upload timeout bounds a lack of progress, not the whole transfer."""
    TIMEOUT=0.5
    def setUp(self):
        import throughput_client
        self.client=throughput_client
        for name in ('SOCKET_TIMEOUT_SECONDS','FLOOR_BYTES_PER_SECOND'):
            self.addCleanup(setattr,throughput_client,name,getattr(throughput_client,name))
        throughput_client.SOCKET_TIMEOUT_SECONDS=self.TIMEOUT
        self.sender,self.receiver=socket.socketpair()
        self.addCleanup(self.sender.close);self.addCleanup(self.receiver.close)
        self.data=hashlib.shake_256(b'pacing').digest(4*1024*1024)
        self.received=bytearray()
    def drain(self):
        # 128 KiB every 50 ms: the whole transfer lasts several timeouts while
        # no single wait approaches one. Socket buffers differ by platform, so
        # the pace is set in bytes rather than per read.
        while True:
            target=len(self.received)+128*1024
            while len(self.received)<target:
                block=self.receiver.recv(65536)
                if not block:return
                self.received.extend(block)
            time.sleep(0.05)
    def test_slow_upload_outlasts_the_timeout(self):
        with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
            draining=pool.submit(self.drain);began=time.monotonic()
            self.client.send_all(self.sender,self.data)
            elapsed=time.monotonic()-began
            self.sender.close();draining.result(timeout=30)
        self.assertGreater(elapsed,2*self.TIMEOUT)
        self.assertEqual(bytes(self.received),self.data)
    def test_stalled_upload_times_out(self):
        began=time.monotonic()
        with self.assertRaises(socket.timeout):self.client.send_all(self.sender,self.data)
        self.assertLess(time.monotonic()-began,10*self.TIMEOUT)
    def test_upload_below_the_floor_rate_fails(self):
        # The floor allows this transfer about one timeout in total.
        self.client.FLOOR_BYTES_PER_SECOND=1024*1024*1024
        with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
            draining=pool.submit(self.drain)
            with self.assertRaises(self.client.MeasurementFailed):
                self.client.send_all(self.sender,self.data)
            self.sender.close();draining.result(timeout=30)
        self.assertLess(len(self.received),len(self.data))
