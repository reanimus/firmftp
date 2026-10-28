import hashlib
import json
from pathlib import Path
import unittest

ROOT=Path(__file__).resolve().parents[2]

class NetworkProvenance(unittest.TestCase):
    def test_pinned_lwip_snapshot(self):
        index=json.loads((ROOT/'libraries/lwip.upstream.json').read_text())
        self.assertEqual(index['commit'],'77dcd25a72509eb83f72b033d219b1d40cd8eb95')
        self.assertEqual(index['license'],'BSD-3-Clause')
        files={str(p.relative_to(ROOT/'libraries/lwip')) for p in (ROOT/'libraries/lwip').rglob('*') if p.is_file()}
        self.assertEqual(files,set(index['files']))
        recipe=json.loads((ROOT/'libraries/dependencies.json').read_text())
        patched=next(item for item in recipe['libraries'] if item['name']=='lwip')['patched_files']
        self.assertEqual(set(patched),{'src/apps/mdns/mdns.c'})
        for name,digest in index['files'].items():
            digest=patched.get(name,digest)
            self.assertEqual(hashlib.sha256((ROOT/'libraries/lwip'/name).read_bytes()).hexdigest(),digest,name)
