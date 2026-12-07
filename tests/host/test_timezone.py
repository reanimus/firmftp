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

    def test_location_coordinates_and_verified_archive(self):
        import io
        import re
        import tarfile
        import timezone_data
        cache, manifest = timezone_data.prepare()
        archives = {name: (cache / name).read_bytes() for name in manifest['pin']['archives']}
        locations = timezone_data.location_source(archives, manifest['zones'])
        self.assertEqual(locations, (ROOT / 'build/generated/timezone_locations.inc').read_text())
        rows = re.findall(r'\{(\d+), (-?\d+), (-?\d+)\}', locations)
        self.assertGreater(len(rows), 300)
        seen = {}
        for index, latitude, longitude in rows:
            name = manifest['zones'][int(index)]
            self.assertNotIn(name, seen)
            self.assertLessEqual(abs(int(latitude)), 9000)
            self.assertLessEqual(abs(int(longitude)), 18000)
            seen[name] = (int(latitude), int(longitude))
        self.assertEqual(seen['America/Los_Angeles'], (3405, -11824))
        stream = io.BytesIO()
        with tarfile.open(fileobj=stream, mode='w') as archive:
            data = b'US\t+9999-11814\tAmerica/Los_Angeles\n'
            info = tarfile.TarInfo('zone.tab')
            info.size = len(data)
            archive.addfile(info, io.BytesIO(data))
        with self.assertRaises(ValueError):
            timezone_data.location_source({'fake': stream.getvalue()}, manifest['zones'])
