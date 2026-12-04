"""DSP executable placement is opt-in and stays within read-only code pages."""
import struct
import unittest
from verify_firm import DSP_BASE, DSP_LIMIT, ui_code_range

class UiLayout(unittest.TestCase):
    def image(self, address=DSP_BASE, size=4096, flags=6, name=b'.ui_text'):
        names=b'\0.shstrtab\0'+name+b'\0'
        elf=bytearray(52+120+len(names))
        struct.pack_into('<I',elf,32,52)
        struct.pack_into('<HHH',elf,46,40,3,1)
        struct.pack_into('<10I',elf,92,1,3,0,0,172,len(names),0,0,1,0)
        struct.pack_into('<10I',elf,132,11,1,flags,address,0,size,0,0,4096,0)
        elf[172:]=names
        return elf

    def test_code_pages_and_legacy_absence(self):
        self.assertEqual(ui_code_range(self.image()),(DSP_BASE,4096))
        self.assertIsNone(ui_code_range(self.image(name=b'.rodata')))

    def test_writable_misaligned_empty_and_guard_page_rejected(self):
        for args in ({'flags':7},{'flags':3},{'size':0},{'size':4095},
                     {'address':DSP_BASE+4096},{'size':DSP_LIMIT-DSP_BASE+4096}):
            with self.subTest(args=args),self.assertRaises(ValueError):
                ui_code_range(self.image(**args))
