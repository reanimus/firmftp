import hashlib
import json
from pathlib import Path
import unittest

ROOT=Path(__file__).resolve().parents[2]

class NetworkProvenance(unittest.TestCase):
    def test_pinned_lwip_snapshot(self):
        index=json.loads((ROOT/'libraries/lwip.upstream.json').read_text())
        self.assertEqual(index['commit'],'a33328d0ee94ad4d4656dcf80cc60b83cba941e2')
        self.assertEqual(index['license'],'BSD-3-Clause')
        files={str(p.relative_to(ROOT/'libraries/lwip')) for p in (ROOT/'libraries/lwip').rglob('*') if p.is_file()}
        self.assertEqual(files,set(index['files']))
        recipe=json.loads((ROOT/'libraries/dependencies.json').read_text())
        patched=next(item for item in recipe['libraries'] if item['name']=='lwip')['patched_files']
        self.assertEqual(set(patched),{'src/apps/mdns/mdns.c', 'src/core/ipv4/ip4.c', 'src/apps/sntp/sntp.c'})
        for name,digest in index['files'].items():
            digest=patched.get(name,digest)
            self.assertEqual(hashlib.sha256((ROOT/'libraries/lwip'/name).read_bytes()).hexdigest(),digest,name)
