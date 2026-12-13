"""Check native PNG output against independent, row-major LVGL previews."""
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import zlib


class ScreenshotTest(unittest.TestCase):
    def test_native_pixels(self):
        with tempfile.TemporaryDirectory() as folder:
            bottom, top, png = (Path(folder) / name for name in
                                ('bottom.ppm', 'top.ppm', 'both.png'))
            subprocess.run(['build/host/test-app-ui', bottom, top, 'connect', png],
                           check=True)
            data = png.read_bytes()
            self.assertEqual(data[:8], b'\x89PNG\r\n\x1a\n')
            offset = 8
            compressed = bytearray()
            while offset < len(data):
                size, tag = struct.unpack_from('>I4s', data, offset)
                body = data[offset + 8:offset + 8 + size]
                crc, = struct.unpack_from('>I', data, offset + 8 + size)
                self.assertEqual(crc, zlib.crc32(tag + body))
                if tag == b'IHDR':
                    self.assertEqual(struct.unpack('>IIBBBBB', body),
                                     (400, 480, 8, 2, 0, 0, 0))
                elif tag == b'IDAT':
                    compressed.extend(body)
                offset += 12 + size
            self.assertEqual(tag, b'IEND')
            pixels = zlib.decompress(compressed)
            self.assertEqual(len(pixels), 1201 * 480)
            for image, width, start in [(top, 400, 0), (bottom, 320, 240)]:
                reference = image.read_bytes().split(b'\n', 3)[3]
                margin = bytes((400 - width) // 2 * 3)
                for y in range(240):
                    offset = (start + y) * 1201
                    self.assertEqual(pixels[offset], 0)  # PNG filter None
                    expected = margin + reference[y*width*3:(y+1)*width*3] + margin
                    # Bit replication and the PPM's integer scaling can differ by one.
                    actual = pixels[offset+1:offset+1201]
                    self.assertLessEqual(max(abs(a-b) for a, b in zip(actual, expected)), 1)
