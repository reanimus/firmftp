"""Protect upstream, generated and non-C sources from formatting mutations."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
import format_code


class FormatScope(unittest.TestCase):
    def test_only_owned_c_and_cpp(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            owned = {'source/app.c', 'include/app.h', 'tests/host/test_app.cpp'}
            excluded = {
                'source/tool.py', 'tests/host/test_app.py',
                'upstream/lib/example.c', 'libraries/lib/example.c',
                'source/wpa_upstream/wpa.c', *format_code.EXCLUDED,
            }
            for name in owned | excluded:
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text('/* deliberately unformatted fixture */')
            actual = {path.relative_to(root).as_posix()
                      for path in format_code.source_files(root)}
            self.assertEqual(actual, owned)

    def test_symlink_source_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            (root / 'source').mkdir()
            (root / 'original.c').write_text('/* outside selected scope */')
            (root / 'source/linked.c').symlink_to(root / 'original.c')
            with self.assertRaisesRegex(ValueError, 'symlink source'):
                format_code.source_files(root)
