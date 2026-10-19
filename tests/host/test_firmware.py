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
        self.slots=(0x20,0x10,0x2c,0x38)
        for offset,value in ((0,0x524c00),(4,0x3ed),(0x28,0x53fe18),(0x34,0x527000)):
            struct.pack_into('<I',self.code,offset,value)
        for i,b in enumerate(self.p['blobs']):
            body=bytes([65+i])*(12+i)
            if i==1: body=b'\xff'+body[1:]
            b['size']=len(body); b['sha256']=hashlib.sha256(body).hexdigest()
            pos=64+i*64
            struct.pack_into('<II',self.code,self.slots[i],firmware.CODE_BASE+pos+len(body),firmware.CODE_BASE+pos)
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
    def test_unfamiliar_hash_warns_and_pointer_overflow_fails(self):
        self.code[64]^=1
        blobs=firmware.extract(self.code,self.p)
        self.assertEqual(firmware.mismatched_blobs(blobs,self.p),['database.bin'])
        struct.pack_into('<II',self.code,0x20,0xffffffff,0xfffffff0)
        with self.assertRaises(firmware.FirmwareError): firmware.extract(self.code,self.p)
    def test_variable_main_size_and_ambiguous_candidates(self):
        start=128; body=b'\xff'+b'Q'*30
        self.code[start:start+len(body)]=body
        struct.pack_into('<II',self.code,0x10,firmware.CODE_BASE+start+len(body),firmware.CODE_BASE+start)
        blobs=firmware.extract(self.code,self.p)
        self.assertEqual(blobs['main_type4.bin'],body)
        self.assertEqual(firmware.mismatched_blobs(blobs,self.p),['main_type4.bin'])
        parent=Path(tempfile.mkdtemp(prefix='firmftp-fw-variant-')).resolve()
        firmware.write_set(parent/self.p['id'],blobs,self.p)
        # Type 1 has a distinct, valid compressed image; only slot 4 is selected.
        self.code[320:336]=b'\xfe'+b'R'*15
        struct.pack_into('<II',self.code,8,firmware.CODE_BASE+336,firmware.CODE_BASE+320)
        self.assertEqual(firmware.extract(self.code,self.p)['main_type4.bin'],body)
        self.code[384:448]=self.code[:64]
        with self.assertRaisesRegex(firmware.FirmwareError,'Ambiguous'):
            firmware.carve(self.code,self.p)
    def test_main_format_and_capacity(self):
        for size in (41043,41056,42072,42105,42114,42475,43000):
            body=b'\xff'+b'Q'*(size-1)
            self.assertGreater(firmware.expanded_main_size(body,45592),0)
        for body,limit in ((b'',45592),(b'\xff'*8,45592),(b'\xffQQQ',2),(b'x'*43001,45592)):
            with self.assertRaises(firmware.FirmwareError): firmware.expanded_main_size(body,limit)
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
    def test_pool_bounds_and_no_hash_based_fallback(self):
        for offset,value in ((0,0),(4,0),(0x28,0),(0x34,0),(0x24,firmware.CODE_BASE),
                             (0x14,firmware.CODE_BASE+64)):
            code=bytearray(self.code); struct.pack_into('<I',code,offset,value)
            with self.assertRaises(firmware.FirmwareError): firmware.extract(code,self.p)
        self.assertEqual(firmware.extract(self.code[:271],self.p),self.blobs)
if __name__=='__main__': unittest.main()
