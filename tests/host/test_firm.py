import hashlib
from pathlib import Path
import struct
import tempfile
import unittest
from verify_firm import verify, verify_work_arena

class FirmTests(unittest.TestCase):
    def image(self):
        b=bytearray(1536); b[:4]=b"FIRM"
        struct.pack_into("<II",b,8,0x1ff89034,0x08000040)
        for i,addr in enumerate((0x08000040,0x1ff89000)):
            struct.pack_into("<IIII",b,0x40+48*i,512*(i+1),addr,512,i)
            b[0x50+48*i:0x70+48*i]=hashlib.sha256(b[512*(i+1):512*(i+2)]).digest()
        return b
    def check_image(self,b):
        d=Path(tempfile.mkdtemp(prefix="firmftp-host-"))
        p=d/"test.firm"
        try:
            p.write_bytes(b); return verify(p)
        finally:
            p.unlink(); d.rmdir()
    def test_arena_must_be_noload_bounded_and_exclusive(self):
        b=bytearray(256);struct.pack_into('<I',b,32,64);struct.pack_into('<HHH',b,46,40,3,1)
        names=b'\0.shstrtab\0.m4_work\0';b[200:200+len(names)]=names
        struct.pack_into('<10I',b,104,1,3,0,0,200,len(names),0,0,1,0)
        struct.pack_into('<10I',b,144,11,8,3,0x20000000,0,0x180000,0,0,32,0)
        self.assertTrue(verify_work_arena(b))
        for off,val in ((148,1),(152,7),(156,0x20000020),(164,0x200020),(176,4)):
            bad=bytearray(b);struct.pack_into('<I',bad,off,val)
            with self.assertRaises(ValueError):verify_work_arena(bad)
    def test_valid(self): self.assertEqual(self.check_image(self.image())["bytes"],1536)
    def test_corruption(self):
        for offset in (0,8,12,0x40,0x44,0x48,0x4c,0x50,0xa0,512,1535):
            b=self.image(); b[offset]^=1
            with self.subTest(offset=offset),self.assertRaises(ValueError): self.check_image(b)
    def test_truncated(self):
        for n in (0,4,511,512,1024,1535):
            with self.subTest(n=n),self.assertRaises(ValueError): self.check_image(self.image()[:n])
    def test_extra_bytes(self):
        with self.assertRaises(ValueError): self.check_image(self.image()+b"secret")
    def test_overlap(self):
        b=self.image(); struct.pack_into("<I",b,0x70,512)
        with self.assertRaises(ValueError): self.check_image(b)

if __name__=="__main__": unittest.main()
