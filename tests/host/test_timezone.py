"""Compare the production TZif reader against Python's independent reader."""
import datetime
import json
from pathlib import Path
import subprocess
import unittest
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[2]


class Timezones(unittest.TestCase):
    def test_all_zones_against_zoneinfo(self):
        version = json.loads((ROOT / 'config/tzdb.json').read_text())['version']
        output = subprocess.check_output([str(ROOT / 'build/host/test-timezone'), '--samples'], cwd=ROOT, text=True)
        loaded = {}
        checks = 0
        for line in output.splitlines():
            name, stamp, offset = line.split()
            if name not in loaded:
                with (ROOT / 'build/tzdb' / version / 'zoneinfo' / name).open('rb') as stream:
                    loaded[name] = ZoneInfo.from_file(stream)
            utc = datetime.datetime.fromtimestamp(int(stamp), datetime.timezone.utc)
            expected = int(utc.astimezone(loaded[name]).utcoffset().total_seconds())
            self.assertEqual(int(offset), expected, (name, stamp))
            checks += 1
        self.assertGreater(checks, 3000)

    def test_pin_and_cache(self):
        import timezone_data
        cache, manifest = timezone_data.prepare()
        self.assertGreater(len(manifest['zones']), 500)
        self.assertEqual(timezone_data.names(), manifest['zones'])
        self.assertTrue((cache / 'LICENSE').is_file())
