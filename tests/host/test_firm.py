import hashlib
from pathlib import Path
import struct
import tempfile
import unittest
from verify_firm import FCRAM_CODE_HEAP_SIZE, FCRAM_IMAGE_BASE, FCRAM_IMAGE_LIMIT, APP_STACK_HEAP_SIZE, APP_STACK_BASE, APP_STACK_SIZE, HEAP_SIZE, PRE_TIMEZONE_HEAP_SIZE, FCRAM_DATA_BASE, FCRAM_DATA_LIMIT, verify, verify_work_arena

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


class MemoryLayoutTests(unittest.TestCase):
    def image(self):
        image = bytearray(512 + 512 + 0x1200 + 512)
        image[:4] = b'FIRM'
        struct.pack_into('<II', image, 8, 0x1ff89034, 0x08000040)
        offset = 512
        for index, (address, size, method) in enumerate((
                (0x08000040, 512, 0), (0x1ff89000, 0x1200, 1),
                (0x1ff00000, 512, 1))):
            struct.pack_into('<4I', image, 0x40 + 48 * index, offset, address, size, method)
            image[0x50 + 48 * index:0x70 + 48 * index] = hashlib.sha256(
                image[offset:offset + size]).digest()
            offset += size
        return image

    def elf(self, cpu):
        elf = bytearray(2048)
        elf[:7] = b'\x7fELF\x01\x01\x01'
        struct.pack_into('<H', elf, 18, 40)
        segments = [(0x08000040, 16, 16, 5)] if cpu == 'arm9' else [
            (0x1ff89000, 128, 128, 5), (0x1ff8a000, 32, 128, 6),
            (0x1ff00000, 32, 32, 4)]
        struct.pack_into('<4I', elf, 24, 0x08000040 if cpu == 'arm9' else 0x1ff89034,
                         52, 256, 0x05000000 | (0x400 if cpu == 'arm11' else 0))
        struct.pack_into('<5H', elf, 42, 32, len(segments), 40, 4, 1)
        offset = 1024
        for index, (address, size, memsize, flags) in enumerate(segments):
            struct.pack_into('<8I', elf, 52 + 32 * index,
                             1, offset, address, address, size, memsize, flags, 4)
            offset += size
        names = b'\0.shstrtab\0.ftp_work\0.newlib_heap\0'
        elf[512:512 + len(names)] = names
        struct.pack_into('<10I', elf, 296, 1, 3, 0, 0, 512, len(names), 0, 0, 1, 0)
        struct.pack_into('<10I', elf, 336, 11, 8, 3, 0x20000000, 0, 0x200000, 0, 0, 32, 0)
        struct.pack_into('<10I', elf, 376, 21, 8, 3, 0x20200000, 0, 0x100000, 0, 0, 32, 0)
        return elf

    def check(self, image=None, elf=None):
        with tempfile.TemporaryDirectory(prefix='firmftp-layout-') as directory:
            root = Path(directory)
            path = root / 'firmftp.firm'
            path.write_bytes(self.image() if image is None else image)
            (root / 'arm9.elf').write_bytes(self.elf('arm9'))
            (root / 'arm11.elf').write_bytes(self.elf('arm11') if elf is None else elf)
            return verify(path, root)

    def test_unified_heap_and_legacy_rollback_bounds(self):
        legacy = self.elf('arm11')
        self.assertTrue(verify_work_arena(legacy, require_heap=True))
        with self.assertRaisesRegex(ValueError, 'newlib'):
            verify_work_arena(legacy, require_heap=True, expected_heap_size=HEAP_SIZE)
        previous = bytearray(legacy)
        struct.pack_into('<I', previous, 396, PRE_TIMEZONE_HEAP_SIZE)
        self.check(elf=previous)  # Existing 126 MiB archives remain valid.
        unified = bytearray(legacy)
        struct.pack_into('<I', unified, 396, HEAP_SIZE)
        self.assertTrue(verify_work_arena(unified, require_heap=True,
                                         expected_heap_size=HEAP_SIZE))
        self.check(elf=unified)
        for size in (HEAP_SIZE - 32, HEAP_SIZE + 32, 0xfe00000):
            struct.pack_into('<I', unified, 396, size)
            with self.subTest(size=size), self.assertRaisesRegex(ValueError, 'newlib'):
                self.check(elf=unified)

    def test_three_sections_and_separate_noload_heap(self):
        self.assertEqual(len(self.check()['sections']), 3)

    def test_dsp_must_be_readonly_nonexecutable_and_initialized(self):
        for offset, value in ((52 + 64 + 24, 5), (52 + 64 + 24, 6),
                              (52 + 64 + 20, 64), (52 + 64, 0)):
            elf = self.elf('arm11')
            struct.pack_into('<I', elf, offset, value)
            with self.subTest(offset=offset, value=value), self.assertRaises(ValueError):
                self.check(elf=elf)

    def test_heap_is_required_bounded_and_noload(self):
        for offset, value in ((380, 1), (384, 7), (388, 0x201ffff0),
                              (396, 0x200000), (408, 4), (376, 0)):
            elf = self.elf('arm11')
            struct.pack_into('<I', elf, offset, value)
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                self.check(elf=elf)

    def test_heap_cannot_be_a_load_segment(self):
        elf = self.elf('arm11')
        struct.pack_into('<II', elf, 52 + 32 + 8, 0x20200000, 0x20200000)
        with self.assertRaises(ValueError):
            self.check(elf=elf)

    def test_dsp_guard_and_axi_reserved_page(self):
        for index, address in ((1, 0x1fffefc0), (2, 0x1ff7eff0)):
            elf = self.elf('arm11')
            struct.pack_into('<II', elf, 52 + index * 32 + 8, address, address)
            with self.subTest(index=index), self.assertRaisesRegex(ValueError, 'CPU RAM'):
                self.check(elf=elf)

    def test_dsp_file_bytes_must_match_elf(self):
        elf = self.elf('arm11')
        elf[1024 + 128 + 32] = 1
        with self.assertRaisesRegex(ValueError, 'ELF bytes'):
            self.check(elf=elf)

    def test_dsp_firm_hash_and_destination(self):
        for offset in (0xa4, 0xac, 0xb0, len(self.image()) - 1):
            image = self.image()
            image[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                self.check(image=image)

    def test_malformed_fourth_section_is_rejected(self):
        image = self.image()
        image[0xd0] = 1
        with self.assertRaises(ValueError):
            self.check(image=image)


class EmbeddedTimezoneLayoutTests(unittest.TestCase):
    image = MemoryLayoutTests.image
    elf = MemoryLayoutTests.elf
    check = MemoryLayoutTests.check

    # Add the fourth section to the existing fixtures; keep old archive coverage.
    def embedded_image(self):
        image = self.image()
        offset = len(image)
        image.extend(bytes(512))
        struct.pack_into('<4I', image, 0xd0, offset, FCRAM_DATA_BASE, 512, 1)
        image[0xe0:0x100] = hashlib.sha256(image[offset:]).digest()
        return image

    def embedded_elf(self):
        elf = self.elf('arm11')
        struct.pack_into('<H', elf, 44, 4)  # Program headers.
        struct.pack_into('<H', elf, 48, 5)  # Section headers.
        struct.pack_into('<8I', elf, 52 + 96, 1, 1536, FCRAM_DATA_BASE,
                         FCRAM_DATA_BASE, 512, 512, 4, 4096)
        names = b'\0.shstrtab\0.ftp_work\0.newlib_heap\0.timezone\0'
        elf[512:512 + len(names)] = names
        struct.pack_into('<I', elf, 296 + 20, len(names))
        struct.pack_into('<I', elf, 396, HEAP_SIZE)
        struct.pack_into('<10I', elf, 416, names.index(b'.timezone'), 1, 2,
                         FCRAM_DATA_BASE, 1536, 512, 0, 0, 4096, 0)
        return elf

    def test_fcram_executable_image_reservations(self):
        elf = self.embedded_elf()
        elf.extend(bytes(12288 - len(elf)))
        names = b'\0.shstrtab\0.ftp_work\0.newlib_heap\0.fcram_rodata\0.app_stack\0.fcram_text\0'
        elf[800:800 + len(names)] = names
        struct.pack_into('<I', elf, 296 + 16, 800)
        struct.pack_into('<I', elf, 296 + 20, len(names))
        struct.pack_into('<H', elf, 48, 7)
        struct.pack_into('<I', elf, 396, FCRAM_CODE_HEAP_SIZE)
        struct.pack_into('<10I', elf, 416, names.index(b'.fcram_rodata'), 1, 2,
                         FCRAM_IMAGE_BASE + 4096, 8192, 4096, 0, 0, 4096, 0)
        struct.pack_into('<10I', elf, 456, names.index(b'.app_stack'), 8, 3,
                         APP_STACK_BASE, 0, APP_STACK_SIZE, 0, 0, 4096, 0)
        struct.pack_into('<10I', elf, 496, names.index(b'.fcram_text'), 1, 6,
                         FCRAM_IMAGE_BASE, 4096, 4096, 0, 0, 4096, 0)
        self.assertTrue(verify_work_arena(elf, require_heap=True,
                         expected_heap_size=FCRAM_CODE_HEAP_SIZE, require_timezone=True))
        for offset, value in ((504, 7), (508, FCRAM_IMAGE_BASE + 4096),
                              (516, 4097), (528, 32), (424, 6),
                              (428, FCRAM_IMAGE_LIMIT), (396, APP_STACK_HEAP_SIZE)):
            bad = bytearray(elf)
            struct.pack_into('<I', bad, offset, value)
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                verify_work_arena(bad, require_heap=True, require_timezone=True)
        image = self.embedded_image()
        struct.pack_into('<I', image, 0xd4, FCRAM_IMAGE_BASE)
        self.assertEqual(FirmTests().check_image(image)['sections'][3]['address'], hex(FCRAM_IMAGE_BASE))
        for address in (FCRAM_IMAGE_BASE + 4096, FCRAM_IMAGE_LIMIT, APP_STACK_BASE):
            struct.pack_into('<I', image, 0xd4, address)
            with self.assertRaises(ValueError):
                FirmTests().check_image(image)

    def test_guarded_application_stack(self):
        elf = self.embedded_elf()
        names = b'\0.shstrtab\0.ftp_work\0.newlib_heap\0.timezone\0.app_stack\0'
        elf[512:512 + len(names)] = names
        struct.pack_into('<I', elf, 296 + 20, len(names))
        struct.pack_into('<H', elf, 48, 6)
        struct.pack_into('<I', elf, 396, APP_STACK_HEAP_SIZE)
        struct.pack_into('<10I', elf, 456, names.index(b'.app_stack'), 8, 3,
                         APP_STACK_BASE, 0, APP_STACK_SIZE, 0, 0, 4096, 0)
        self.assertTrue(verify_work_arena(elf, require_heap=True,
                         expected_heap_size=APP_STACK_HEAP_SIZE, require_timezone=True))
        self.check(self.embedded_image(), elf)
        # No loaded bytes, executable stack, wrong alignment or missing guards.
        for field, value in ((4, 1), (8, 7), (12, APP_STACK_BASE - 4096),
                             (20, APP_STACK_SIZE + 4096), (32, 32)):
            bad = bytearray(elf)
            struct.pack_into('<I', bad, 456 + field, value)
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, 'stack'):
                verify_work_arena(bad, require_heap=True, require_timezone=True)
        for size in (HEAP_SIZE, APP_STACK_HEAP_SIZE):
            bad = bytearray(elf)
            struct.pack_into('<I', bad, 396, size)
            if size == APP_STACK_HEAP_SIZE:
                struct.pack_into('<H', bad, 48, 5)  # Missing stack reservation.
            with self.assertRaisesRegex(ValueError, 'stack'):
                verify_work_arena(bad, require_heap=True, require_timezone=True)

    def test_fcram_constants_section_and_budget_report(self):
        from memory_report import measure, render
        elf = self.embedded_elf()
        names = b'\0.shstrtab\0.ftp_work\0.newlib_heap\0.fcram_rodata\0'
        elf[512:512 + len(names)] = names
        struct.pack_into('<I', elf, 316, len(names))
        self.check(self.embedded_image(), elf)
        report = measure(self.elf('arm9'), elf)
        regions = report['regions']
        self.assertEqual(regions['ARM9 AHB']['used'], 16)
        # Includes the gap to the second AXI segment and its BSS, not just file bytes.
        self.assertEqual(regions['ARM11 AXI']['used'], 0x1080)
        self.assertEqual(regions['DSP']['used'], 4096)
        self.assertEqual(regions['FCRAM constants']['used'], 512)
        self.assertEqual(regions['FCRAM workspace']['free'], 0)
        self.assertEqual(report['heap_capacity'], HEAP_SIZE)
        for region in regions.values():
            self.assertEqual(region['used'] + region['free'], region['capacity'])
        text = render([dict(mode=mode, memory=report, validation={'bytes': 1234},
                            build_id=mode) for mode in ('debug', 'release')])
        self.assertIn('1,234 bytes; heap capacity 125 MiB', text)
        self.assertIn('not measured runtime availability', text)
        struct.pack_into('<I', elf, 52 + 64 + 20, 0x80000)
        with self.assertRaisesRegex(ValueError, 'Memory budget exceeded: DSP'):
            measure(self.elf('arm9'), elf)

    def test_current_build_cannot_omit_embedded_section(self):
        with tempfile.TemporaryDirectory(prefix='firmftp-timezone-') as directory:
            path = Path(directory)/'firmftp.firm'
            path.write_bytes(self.image())
            with self.assertRaisesRegex(ValueError, 'Missing embedded timezone'):
                verify(path, require_timezone=True)

    def test_embedded_section_and_excluded_heap(self):
        result = self.check(self.embedded_image(), self.embedded_elf())
        self.assertEqual(len(result['sections']), 4)
        self.assertEqual(result['sections'][3]['address'], hex(FCRAM_DATA_BASE))
        self.assertTrue(verify_work_arena(self.embedded_elf(), require_heap=True,
                                         require_timezone=True))

    def test_timezone_cannot_be_writable_executable_or_noload(self):
        for offset, value in ((172, 6), (172, 5), (168, 1024), (148, 0),
                              (420, 8), (424, 3), (428, FCRAM_DATA_BASE + 32), (448, 32)):
            elf = self.embedded_elf()
            struct.pack_into('<I', elf, offset, value)
            with self.subTest(offset=offset, value=value), self.assertRaises(ValueError):
                self.check(self.embedded_image(), elf)

    def test_timezone_must_be_present_in_elf_and_match_firm(self):
        for offset in (1536, 1024):
            elf = self.embedded_elf()
            elf[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                self.check(self.embedded_image(), elf)
        elf = self.embedded_elf()
        struct.pack_into('<H', elf, 44, 3)
        with self.assertRaisesRegex(ValueError, 'timezone load'):
            self.check(self.embedded_image(), elf)
        elf = self.embedded_elf()
        struct.pack_into('<H', elf, 48, 4)
        with self.assertRaisesRegex(ValueError, 'timezone section'):
            self.check(self.embedded_image(), elf)

    def test_timezone_does_not_share_workspace_or_old_heap(self):
        elf = self.embedded_elf()
        struct.pack_into('<I', elf, 396, PRE_TIMEZONE_HEAP_SIZE)
        with self.assertRaisesRegex(ValueError, 'newlib'):
            self.check(self.embedded_image(), elf)
        for address in (0x20000000, 0x20200000, FCRAM_DATA_LIMIT):
            image = self.embedded_image()
            struct.pack_into('<I', image, 0xd4, address)
            with self.subTest(address=address), self.assertRaises(ValueError):
                self.check(image, self.embedded_elf())

    def test_database_hash_and_truncation(self):
        image = self.embedded_image()
        image[-1] ^= 1
        with self.assertRaisesRegex(ValueError, 'hash'):
            self.check(image, self.embedded_elf())
        with self.assertRaises(ValueError):
            self.check(self.embedded_image()[:-1], self.embedded_elf())


if __name__ == "__main__":
    unittest.main()
