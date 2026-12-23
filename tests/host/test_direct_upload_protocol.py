"""Direct resume across process restart, using the actual FTP state machine."""
import ftplib
import io
import socket
import struct
import subprocess
import tempfile
import time
import unittest
from pathlib import Path
from build import ROOT

class DirectUploadTests(unittest.TestCase):
    def setUp(self):
        self.root=Path(tempfile.mkdtemp(prefix='direct-',dir=ROOT/'build/host'))
        self.errors=(self.root/'stderr').open('w+')
        self.server=None;self.start_server();self.addCleanup(self.errors.close)
        self.addCleanup(self.stop_server)
    def start_server(self):
        self.server=subprocess.Popen([str(ROOT/'build/host/ftp-posix'),str(self.root),'4','direct'],stdout=subprocess.PIPE,stderr=self.errors,text=True)
        self.port=int(self.server.stdout.readline())
    def stop_server(self):
        if self.server is None:return
        self.server.terminate();code=self.server.wait(timeout=10);self.server.stdout.close();self.server=None
        self.assertEqual(code,0)
    def connect(self):
        f=ftplib.FTP();f.connect('127.0.0.1',self.port,timeout=10);f.login('tester','test-only-password');self.addCleanup(f.close);return f
    def retrieve(self,f,name):
        out=bytearray();f.retrbinary('RETR '+name,out.extend);return bytes(out)
    def test_operator_control_compatibility_client(self):
        from ftp_interop_client import check
        result=check('127.0.0.1',self.port,'tester','test-only-password')
        self.assertEqual(result['result'],'PASS',result)
        self.assertFalse((self.root/result['directory']).exists())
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
    def test_direct_append(self):
        # Direct mode checks the size, then opens for writing at that offset.
        f=self.connect();f.voidcmd('TYPE I')
        first=bytes(range(256))*9;second=b'appended'*300
        self.assertTrue(f.storbinary('APPE direct é.bin',io.BytesIO(first)).startswith('226'))
        self.assertTrue(f.storbinary('APPE direct é.bin',io.BytesIO(second)).startswith('226'))
        self.assertEqual((self.root/'direct é.bin').read_bytes(),first+second)
        self.assertEqual(self.retrieve(f,'direct é.bin'),first+second)
        import hashlib
        self.assertEqual(f.sendcmd('XSHA256 direct é.bin'),'250 '+hashlib.sha256(first+second).hexdigest())
        (self.root/'folder').mkdir()
        with self.assertRaises(ftplib.error_perm):f.storbinary('APPE folder',io.BytesIO(b'bad'))
    def partial(self,f,name,payload):
        f.voidcmd('TYPE I');d=f.transfercmd('STOR '+name);d.sendall(payload)
        deadline=time.monotonic()+5
        while time.monotonic()<deadline:
            if (self.root/name).stat().st_size==len(payload):return d
            time.sleep(.005)
        self.fail('Upload did not make progress')
    def test_resume_after_restart(self):
        payload=bytes(range(256))*64+b'final';prefix=payload[:8193];f=self.connect()
        d=self.partial(f,'resume é.bin',prefix)
        self.stop_server();d.close();f.close()
        self.assertEqual((self.root/'resume é.bin').read_bytes(),prefix)
        self.start_server();f=self.connect();f.voidcmd('TYPE I');offset=f.size('resume é.bin');self.assertEqual(offset,len(prefix))
        f.storbinary('STOR resume é.bin',io.BytesIO(payload[offset:]),rest=offset)
        self.assertEqual(self.retrieve(f,'resume é.bin'),payload)
        self.assertFalse(list(self.root.glob('F*.TMP')))
    def test_busy_file_and_interrupted_overwrite(self):
        (self.root/'destination.bin').write_bytes(b'old contents')
        f=self.connect();d=self.partial(f,'destination.bin',b'new partial');other=self.connect()
        with self.assertRaisesRegex(ftplib.error_temp,'^450'):other.storbinary('STOR destination.bin',io.BytesIO(b'collision'))
        with self.assertRaisesRegex(ftplib.error_temp,'^450'):self.retrieve(other,'destination.bin')
        f.close();d.setsockopt(socket.SOL_SOCKET,socket.SO_LINGER,struct.pack('ii',1,0));d.close()
        deadline=time.monotonic()+5
        while True:
            try:out=self.retrieve(other,'destination.bin');break
            except ftplib.error_temp:
                if time.monotonic()>deadline:raise
                time.sleep(.01)
        self.assertEqual(out,b'new partial')
    def test_operator_two_phase_client(self):
        from upload_resume_client import run
        before=run('127.0.0.1',self.port,'tester','test-only-password')
        self.assertEqual(before['result'],'PASS',before)
        self.stop_server();self.start_server()
        after=run('127.0.0.1',self.port,'tester','test-only-password',before)
        self.assertEqual(after['result'],'PASS',after)
        self.assertFalse((self.root/after['directory']).exists())
    def test_invalid_offset_and_shorter_suffix(self):
        f=self.connect();f.storbinary('STOR data',io.BytesIO(b'abcdefghij'))
        with self.assertRaisesRegex(ftplib.error_perm,'^554'):f.storbinary('STOR data',io.BytesIO(b'bad'),rest=11)
        self.assertEqual(self.retrieve(f,'data'),b'abcdefghij')
        f.storbinary('STOR data',io.BytesIO(b'XYZ'),rest=3);self.assertEqual(self.retrieve(f,'data'),b'abcXYZ')
        f.storbinary('STOR data',io.BytesIO(b''),rest=3);self.assertEqual(self.retrieve(f,'data'),b'abc')
        with self.assertRaisesRegex(ftplib.error_perm,'^550'):f.storbinary('STOR /',io.BytesIO(b'bad'))
