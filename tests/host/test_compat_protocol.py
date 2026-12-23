"""Real clients against the actual portable FTP state machine (host-only I/O)."""
import ftplib
import io
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from build import ROOT

class CompatibilityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root=Path(tempfile.mkdtemp(prefix='compat-',dir=ROOT/'build/host'))
        cls.data=bytes(range(256))*16+b'end'
        cls.name='café 日本語 😀.bin'
        (cls.root/cls.name).write_bytes(cls.data)
        os.utime(cls.root/cls.name,(1709251198,1709251198)) # leap-day UTC
        cls.err=(cls.root/'stderr').open('w+')
        cls.server=subprocess.Popen([str(ROOT/'build/host/ftp-posix'),str(cls.root),'4','unlocked'],stdout=subprocess.PIPE,stderr=cls.err,text=True)
        cls.port=int(cls.server.stdout.readline())
    @classmethod
    def tearDownClass(cls):
        cls.server.terminate();code=cls.server.wait(timeout=10);cls.server.stdout.close()
        cls.err.seek(0);error=cls.err.read();cls.err.close()
        if code or 'ERROR:' in error or 'runtime error:' in error:raise AssertionError(error)
    def connect(self):
        f=ftplib.FTP();f.connect('127.0.0.1',self.port,timeout=10);f.login('tester','test-only-password');self.addCleanup(f.close);return f
    def retrieve(self,f,name,rest=None):
        b=bytearray();f.retrbinary('RETR '+name,b.extend,rest=rest);return bytes(b)
    def test_resume_download_boundaries_and_token(self):
        f=self.connect()
        for offset in (0,1,1023,1024,len(self.data)):
            self.assertEqual(self.retrieve(f,self.name,offset),self.data[offset:])
        for offset in (len(self.data)+1,2**32,10**100):
            with self.assertRaisesRegex(ftplib.error_perm,'^554'):self.retrieve(f,self.name,offset)
            self.assertEqual(self.retrieve(f,self.name),self.data)
        for bad in ('-1','1x','1 2',''):
            with self.assertRaisesRegex(ftplib.error_perm,'^501'):f.sendcmd('REST '+bad)
        f.sendcmd('REST 10');f.sendcmd('NOOP');self.assertEqual(self.retrieve(f,self.name),self.data)
        f.sendcmd('TYPE A')
        with self.assertRaisesRegex(ftplib.error_perm,'^504'):f.transfercmd('RETR '+self.name,rest=1)
    def test_utf8_roundtrip_and_metadata(self):
        f=self.connect();f.sendcmd('OPTS UTF8 ON')
        self.assertIn(self.name,f.nlst())
        self.assertEqual(f.sendcmd('MDTM '+self.name),'213 20240229235958')
        facts=dict(f.mlsd());self.assertEqual(facts[self.name],{'type':'file','size':str(len(self.data)),'modify':'20240229235958','perm':'adfrw'})
        self.assertIn(' type=file;size='+str(len(self.data))+';modify=20240229235958;perm=adfrw; /'+self.name, f.sendcmd('MLST '+self.name))
        self.assertIn(' type=dir;',f.sendcmd('MLST'))
        directory='résumé 日本';name=directory+'/é 😀.bin'
        f.mkd(directory);f.storbinary('STOR '+name,io.BytesIO(self.data));self.assertEqual(self.retrieve(f,name),self.data)
        f.rename(name,directory+'/renommé.bin');f.delete(directory+'/renommé.bin');f.rmd(directory)
    def test_fact_selection_and_unsupported_options(self):
        f=self.connect();feat=f.sendcmd('FEAT')
        for item in ('REST STREAM','MDTM','UTF8','MLST Type*;Size*;Modify*;Perm*;'):self.assertIn(item,feat)
        self.assertEqual(f.sendcmd('OPTS MLST Size;Unknown;'),'200 MLST OPTS Size;')
        self.assertEqual(dict(f.mlsd())[self.name],{'size':str(len(self.data))})
        with self.assertRaisesRegex(ftplib.error_perm,'^501'):f.sendcmd('OPTS MLST Type')
        self.assertEqual(dict(f.mlsd())[self.name],{'size':str(len(self.data))})
        self.assertEqual(f.sendcmd('OPTS MLST pErM;Unknown;'),'200 MLST OPTS Perm;')
        self.assertEqual(dict(f.mlsd())[self.name],{'perm':'adfrw'})
        self.assertIn(' perm=celmp; /',f.sendcmd('MLST /'))
        f.sendcmd('OPTS MLST');lines=[];f.retrlines('MLSD',lines.append);self.assertIn(' '+self.name,lines)
        with self.assertRaisesRegex(ftplib.error_perm,'^501'):f.sendcmd('OPTS UTF8 OFF')
    def test_resume_upload_stages_prefix_and_replaces_tail(self):
        f=self.connect();name='reprise é.bin'
        for offset in (0,1,1023,1024,len(self.data)):
            f.storbinary('STOR '+name,io.BytesIO(self.data))
            f.storbinary('STOR '+name,io.BytesIO(b'new tail'),rest=offset)
            self.assertEqual(self.retrieve(f,name),self.data[:offset]+b'new tail')
        f.storbinary('STOR '+name,io.BytesIO(self.data))
        with self.assertRaisesRegex(ftplib.error_perm,'^554'):f.storbinary('STOR '+name,io.BytesIO(b'bad'),rest=len(self.data)+1)
        self.assertEqual(self.retrieve(f,name),self.data)
        with self.assertRaisesRegex(ftplib.error_perm,'^550'):f.storbinary('STOR missing-prefix',io.BytesIO(b'bad'),rest=1)
        f.delete(name)
    def test_mfmt_roundtrip_rounding_invalid_and_authorization(self):
        f=self.connect();name='timestamp é.bin';f.storbinary('STOR '+name,io.BytesIO(self.data))
        self.assertIn(' MFMT',f.sendcmd('FEAT'))
        self.assertEqual(f.sendcmd('MFMT 20240229235959.999 '+name),'213 Modify=20240229235958; /'+name)
        self.assertEqual(f.sendcmd('MDTM '+name),'213 20240229235958')
        self.assertEqual(dict(f.mlsd())[name]['modify'],'20240229235958')
        self.assertEqual(self.retrieve(f,name),self.data)
        for stamp in ('20230229235959','20240230235959','20240229235960','20240229235959.','20240229235959Z','bad'):
            with self.assertRaisesRegex(ftplib.error_perm,'^501'):f.sendcmd('MFMT '+stamp+' '+name)
        for path in ('missing-file','/','../escape'):
            with self.assertRaisesRegex(ftplib.error_perm,'^550'):f.sendcmd('MFMT 20240229235958 '+path)
        with self.assertRaisesRegex(ftplib.error_perm,'^550'):f.sendcmd('MFMT 19700101000000 '+name)
        f.delete(name);f.sendcmd('USER tester')
        with self.assertRaisesRegex(ftplib.error_perm,'^530'):f.sendcmd('MFMT 20240229235958 '+self.name)
    def test_long_paths_and_reply_boundaries(self):
        f=self.connect();parts=['long-'+str(i)+'-'+'a'*193 for i in range(4)];directory=''
        for part in parts:
            directory+='/'+part;f.mkd(directory)
        name=directory+'/'+'é'*90+'.bin'
        self.assertGreater(len(name.encode()),980)
        f.storbinary('STOR '+name,io.BytesIO(self.data));self.assertEqual(self.retrieve(f,name),self.data)
        self.assertIn(' '+name,f.sendcmd('MLST '+name))
        f.cwd(directory);self.assertEqual(f.pwd(),directory)
        self.assertIn(name.rsplit('/',1)[1],dict(f.mlsd()))
        f.sendcmd('MFMT 20240229235958 '+name);f.delete(name);f.cwd('/')
        for count in range(len(parts),0,-1):f.rmd('/'+'/'.join(parts[:count]))
        with self.assertRaisesRegex(ftplib.error_perm,'^550'):f.sendcmd('CWD '+'a'*256)
        with self.assertRaisesRegex(ftplib.error_perm,'^550'):f.sendcmd('CWD /'+'a/'*510+'long')
    def test_extras_operator_client(self):
        from compatibility_extras_client import check
        # POSIX/macOS component bytes are limited to 255; the real FatFs C test
        # and hardware request exercise the 765-byte / 255 UTF-16-unit name.
        result=check('127.0.0.1',self.port,'tester','test-only-password',full_fat_name=False)
        self.assertEqual(result['result'],'PASS',result)
        self.assertFalse((self.root/result['directory']).exists())
    def test_operator_client(self):
        from compatibility_client import check
        result=check('127.0.0.1',self.port,'tester','test-only-password')
        self.assertEqual(result['result'],'PASS',result)
        self.assertFalse((self.root/result['directory']).exists())
    def test_malformed_utf8_is_rejected(self):
        for bad in (b'\xc0\xaf',b'\xed\xa0\x80',b'\xf4\x90\x80\x80',b'\xc2\x80',b'\xe2\x82'):
            f=self.connect();f.sock.sendall(b'CWD /'+bad+b'\r\n')
            with self.assertRaisesRegex(ftplib.error_perm,'^500'):f.getresp()
