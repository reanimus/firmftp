"""Verify imported security code and the sole upstream platform-header patch."""
import hashlib
import json
from pathlib import Path
import unittest
ROOT=Path(__file__).resolve().parents[2]
class WpaProvenance(unittest.TestCase):
    def test_pinned_snapshot_and_native_patch(self):
        manifest=json.loads((ROOT/'libraries/wpa_supplicant.upstream.json').read_text())
        self.assertEqual(manifest['commit'],'4c3c58ba96d2f7984e236d0bb25a08d3464e4243')
        self.assertEqual(set(manifest['local_changes']),{'src/utils/includes.h'})
        for name,expected in manifest['files'].items():
            data=(ROOT/'libraries/wpa_supplicant'/name).read_bytes()
            if name in manifest['local_changes']:
                self.assertEqual(hashlib.sha256(data).hexdigest(),manifest['local_changes'][name])
                patched=b'#if !defined(CONFIG_NATIVE_WINDOWS) && !defined(CONFIG_FIRMFTP)'
                self.assertEqual(data.count(patched),1)
                data=data.replace(patched,b'#ifndef CONFIG_NATIVE_WINDOWS')
            self.assertEqual(hashlib.sha256(data).hexdigest(),expected,name)
    def test_extracted_helpers_are_exact(self):
        original=(ROOT/'libraries/wpa_supplicant/src/utils/os_unix.c').read_text()
        adapter=(ROOT/'source/wpa_port/ff_wpa_os_helpers.c').read_text()
        for declaration in ('int os_memcmp_const(', 'void * os_memdup('):
            start=original.index(declaration)
            function=original[start:original.index('\n}',start)+2]
            self.assertIn(function,adapter)
    def test_only_selected_sources_are_linked(self):
        manifest=json.loads((ROOT/'libraries/wpa_supplicant.upstream.json').read_text())
        for wrapper in (ROOT/'source/wpa_upstream').glob('*.c'):
            line=next(x for x in wrapper.read_text().splitlines() if '../../libraries/wpa_supplicant/' in x)
            name=line.split('../../libraries/wpa_supplicant/',1)[1].split('"')[0]
            self.assertIn(name,manifest['files'])
            self.assertNotEqual(name,'src/utils/os_unix.c')
if __name__=='__main__': unittest.main()
