import copy
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import firmware

class FirmwareTests(unittest.TestCase):
    def setUp(self):
        self.p=copy.deepcopy(json.loads(firmware.PROFILE_FILE.read_text())['profiles'][0])
        self.code=bytearray(512)
        self.blobs={}
        for i,b in enumerate(self.p['blobs']):
            body=bytes([65+i])*(12+i)
            b['size']=len(body); b['sha256']=hashlib.sha256(body).hexdigest()
            pos=64+i*64
            struct.pack_into('<II',self.code,i*8,firmware.CODE_BASE+pos+len(body),firmware.CODE_BASE+pos)
            self.code[pos:pos+len(body)]=body
            self.blobs[b['name']]=body
    def ncch(self):
        data=bytearray(0xc00); data[0x100:0x104]=b'NCCH'
        struct.pack_into('<I',data,0x104,len(data)//512)
        data[0x118:0x120]=bytes.fromhex(self.p['nwm_program_id'])[::-1]
        struct.pack_into('<I',data,0x180,0x400); data[0x18f]=4
        struct.pack_into('<II',data,0x1a0,4,2)
        struct.pack_into('<8sII',data,0x800,b'.code',0,len(self.code))
        data[0xa00:]=self.code
        return data
    def test_raw_and_ncch(self):
        self.assertEqual(firmware.extract(self.code,self.p),self.blobs)
        self.assertEqual(firmware.extract(self.ncch(),self.p),self.blobs)
    def test_wrong_title_encrypted_and_ranges(self):
        for offset,value in ((0x118,0),(0x18f,0),(0x1a0,0xff),(0x1a4,0xff),(0x181,0),(0x80c,0xff)):
            data=self.ncch(); data[offset]=value
            with self.assertRaises(firmware.FirmwareError): firmware.extract(data,self.p)
        for n in (0,8,0x104,0x180,0x200,0x800,0xa20):
            with self.assertRaises(firmware.FirmwareError): firmware.extract(self.ncch()[:n],self.p)
    def test_wrong_hash_missing_and_pointer_overflow(self):
        self.code[64]^=1
        with self.assertRaises(firmware.FirmwareError): firmware.extract(self.code,self.p)
        struct.pack_into('<II',self.code,0,0xffffffff,0xfffffff0)
        with self.assertRaises(firmware.FirmwareError): firmware.extract(self.code,self.p)
    def test_lzss_valid_and_corrupt(self):
        # Reverse stream: literals C/B/A then one 18-byte reference to ABC.
        # 5 compressed bytes + control + 8-byte footer, expands to 21 bytes.
        data=bytes([0,0xf0,65,66,67,0x10])+struct.pack('<II',14|(8<<24),7)
        self.assertEqual(firmware.unpack_code(data),b'ABC'*7)
        for d in (b'',b'x'*7,data[:-1],data[:-4]+struct.pack('<I',0xffffffff),
                  bytes([0xff,0xff])+data[2:]):
            with self.assertRaises(firmware.FirmwareError): firmware.unpack_code(d)
    def test_output_refuses_other_directory_symlinks_and_changes(self):
        parent=Path(tempfile.mkdtemp(prefix='firmftp-fw-test-')).resolve()
        out=parent/self.p['id']
        firmware.write_set(out,self.blobs,self.p)
        firmware.write_set(out,self.blobs,self.p)
        self.assertEqual({p.name for p in out.iterdir()},set(self.blobs))
        (out/'stub_data.bin').write_bytes(b'changed')
        with self.assertRaises(firmware.FirmwareError): firmware.write_set(out,self.blobs,self.p)
        with self.assertRaises(firmware.FirmwareError): firmware.write_set(parent,self.blobs,self.p)
        link=parent/'link'; link.symlink_to(out,target_is_directory=True)
        with self.assertRaises(firmware.FirmwareError): firmware.no_symlinks(link/'stub_data.bin')
    def test_partial_write_cleanup(self):
        parent=Path(tempfile.mkdtemp(prefix='firmftp-fw-fail-')).resolve(); out=parent/self.p['id']
        with patch('firmware.os.fsync',side_effect=OSError('simulated write failure')):
            with self.assertRaises(OSError): firmware.write_set(out,self.blobs,self.p)
        self.assertFalse(out.exists()); self.assertEqual(list(parent.iterdir()),[])
    def test_malformed_corpus_bounded(self):
        for n in range(256):
            d=bytes([n])*n
            with self.assertRaises(firmware.FirmwareError): firmware.extract(d,self.p)
    def test_excessive_candidate_hash_work_is_bounded(self):
        code=bytearray(8192); size=self.p['blobs'][0]['size']
        for i in range(257):
            start=firmware.CODE_BASE+4096+i*4
            struct.pack_into('<II',code,i*8,start+size,start)
        with self.assertRaisesRegex(firmware.FirmwareError,'Excessive'):
            firmware.carve(code,self.p)
if __name__=='__main__': unittest.main()
