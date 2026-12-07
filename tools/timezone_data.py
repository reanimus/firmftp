#!/usr/bin/env python3
"""Fetch pinned IANA inputs and build bounded TZif files with upstream zic.

Only the pin and this recipe live in Git. Downloaded source, compiler, catalogue
and zoneinfo stay in build/. Native builds use the verified cached outputs.
"""
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ('africa', 'antarctica', 'asia', 'australasia', 'europe',
           'northamerica', 'southamerica', 'etcetera', 'backward')


def digest(data):
    return hashlib.sha256(data).hexdigest()


def write_generated(path, data):
    """Do not churn identical outputs; publish whole files for parallel readers."""
    if path.is_file() and path.read_bytes() == data:
        return
    descriptor, temporary = tempfile.mkstemp(prefix=path.name + '.', dir=path.parent)
    try:
        with os.fdopen(descriptor, 'wb') as output:
            output.write(data)
        os.replace(temporary, path)
    finally:
        Path(temporary).unlink(missing_ok=True)


def embedded_source(cache, zones):
    """Deduplicate verified TZif bytes; aliases share one immutable byte range.

    The generated index follows the same sorted catalogue used by both CPUs.
    Only ARM11 includes these arrays, in its dedicated FCRAM load section.
    """
    unique = {}
    payload = bytearray()
    entries = []
    for name in zones:
        data = (cache / 'zoneinfo' / name).read_bytes()
        if not 0 < len(data) <= 16384 or not data.startswith(b'TZif'):
            raise ValueError('Invalid embedded timezone: ' + name)
        if data not in unique:
            unique[data] = len(payload)
            payload.extend(data)
        entries.append((unique[data], len(data)))
    if len(payload) + len(entries) * 8 > 512 * 1024:
        raise ValueError('Embedded timezone database exceeds FCRAM reservation')
    source = '// Generated from verified IANA TZif data; do not edit.\n'
    source += 'static const struct { uint32_t offset, length; } zone_data_entries[]\n'
    source += '    TIMEZONE_STORAGE = {\n'
    source += ''.join('  {%d, %d},\n' % entry for entry in entries) + '};\n'
    source += 'static const uint8_t zone_data_bytes[]\n'
    source += '    TIMEZONE_STORAGE = {\n'
    for offset in range(0, len(payload), 16):
        source += '  ' + ', '.join('0x%02x' % byte for byte in payload[offset:offset + 16]) + ',\n'
    return source + '};\n'


def location_source(archives, zones):
    """Read coordinates directly from the hash-verified source archive.

    zone.tab keeps a representative location per country, including locations
    merged by zone1970.tab. Aliases without coordinates remain searchable.
    """
    table = None
    for data in archives.values():
        with tarfile.open(fileobj=io.BytesIO(data)) as archive:
            try:
                table = archive.extractfile('zone.tab').read().decode('utf-8')
            except KeyError:
                continue
    if table is None:
        raise ValueError('Pinned tzdb has no location table')
    import re
    entries = []
    for line in table.splitlines():
        if not line or line.startswith('#'):
            continue
        country, coords, name, *_ = line.split('\t')
        match = re.fullmatch(r'([+-])(\d{2})(\d{2})(\d{2})?([+-])(\d{3})(\d{2})(\d{2})?', coords)
        if not match or name not in zones:
            raise ValueError('Invalid timezone location: ' + line)
        a, b, c, d, e, f, g, h = match.groups()
        if any(int(value or 0) >= 60 for value in (c, d, g, h)):
            raise ValueError("Invalid coordinate minutes/seconds")
        lat = (int(b) + int(c) / 60 + int(d or 0) / 3600) * (-1 if a == '-' else 1)
        lon = (int(f) + int(g) / 60 + int(h or 0) / 3600) * (-1 if e == '-' else 1)
        if not -90 <= lat <= 90 or not -180 <= lon <= 180:
            raise ValueError('Timezone coordinate outside globe')
        entries.append((zones.index(name), round(lat * 100), round(lon * 100)))
    if not entries or len(entries) > 1024:
        raise ValueError('Timezone location table exceeds native bound')
    return ('// Generated from verified IANA zone.tab; public domain.\n'
            'static const struct { uint16_t zone; int16_t latitude, longitude; } zone_locations[] = {\n'
            + ''.join('  {%d, %d, %d},\n' % entry for entry in entries) + '};\n')


def prepare(fetch=False):
    pin = json.loads((ROOT / 'config/tzdb.json').read_text())
    cache = ROOT / 'build/tzdb' / pin['version']
    cache.mkdir(parents=True, exist_ok=True)
    archives = {}
    for name, expected in pin['archives'].items():
        path = cache / name
        if not path.exists():
            if not fetch:
                raise ValueError('Timezone inputs missing: run python3 tools/timezone_data.py')
            url = 'https://data.iana.org/time-zones/releases/' + name
            with urllib.request.urlopen(url, timeout=60) as response:
                data = response.read(2 * 1024 * 1024 + 1)
            if len(data) > 2 * 1024 * 1024 or digest(data) != expected:
                raise ValueError('Timezone download integrity failure: ' + name)
            path.write_bytes(data)
        data = path.read_bytes()
        if digest(data) != expected:
            raise ValueError('Timezone cache integrity failure: ' + name)
        archives[name] = data
    output = cache / 'zoneinfo'
    manifest_path = cache / 'verified.json'
    if manifest_path.exists():
        manifest = json.loads(manifest_path.read_text())
        valid = manifest.get('pin') == pin and all(
            (cache / name).is_file() and digest((cache / name).read_bytes()) == value
            for name, value in manifest.get('files', {}).items())
        valid = valid and digest(json.dumps(manifest.get('files', {}), sort_keys=True).encode()) == pin['output_sha256']
        if valid and manifest.get('files'):
            # The list itself is not independently trusted cache metadata.
            zones = sorted(name[len('zoneinfo/'):] for name in manifest['files']
                           if name.startswith('zoneinfo/'))
            if zones != manifest.get('zones'):
                raise ValueError('Timezone catalogue/cache mismatch')
            generated = ROOT / 'build/generated'
            generated.mkdir(parents=True, exist_ok=True)
            write_generated(generated / 'timezone_catalog.inc', (cache / 'timezone_catalog.inc').read_bytes())
            write_generated(generated / 'timezone_version.h', ('#define TIMEZONE_VERSION ' + json.dumps(pin['version']) + '\n').encode())
            write_generated(generated / 'timezone_embedded.inc', embedded_source(cache, zones).encode())
            write_generated(generated / 'timezone_locations.inc', location_source(archives, zones).encode())
            world = (ROOT / 'assets/timezone-world.svg').read_text()
            write_generated(generated / 'timezone_world.inc', ('static const char timezone_world_svg[] =\n' + json.dumps(world) + ';\n').encode())
            return cache, manifest
    # Extract regular, top-level source files only, with bounded total bytes.
    for data in archives.values():
        with tarfile.open(fileobj=io.BytesIO(data)) as archive:
            for member in archive:
                if member.isfile() and '/' not in member.name and member.name not in ('.', '..'):
                    if member.size > 4 * 1024 * 1024:
                        raise ValueError('Oversized timezone source')
                    (cache / member.name).write_bytes(archive.extractfile(member).read())
    # zic is a build-host executable; always rebuild if outputs need regeneration.
    subprocess.run(['make', '-B', 'zic'], cwd=cache, check=True, stdout=subprocess.DEVNULL)
    subprocess.run([str(cache / 'zic'), '-b', 'slim', '-r', '@0/@' + str(pin['coverage_end']),
                    '-R', '@' + str(pin['coverage_end']), '-d', str(output),
                    *[str(cache / name) for name in SOURCES]], check=True)
    zones = sorted(p.relative_to(output).as_posix() for p in output.rglob('*') if p.is_file())
    if not zones or len(zones) > 1024 or any(len(z) >= 64 for z in zones):
        raise ValueError('Timezone catalogue exceeds native bounds')
    catalog = '// Generated from pinned IANA tzdb; do not edit.\n'
    catalog += 'static const char *const zone_names[] = {\n'
    catalog += ''.join('  ' + json.dumps(name) + ',\n' for name in zones) + '};\n'
    (cache / 'timezone_catalog.inc').write_text(catalog)
    files = {'timezone_catalog.inc': digest(catalog.encode()), 'LICENSE': digest((cache / 'LICENSE').read_bytes())}
    for zone in zones:
        data = (output / zone).read_bytes()
        if len(data) > 16384 or not data.startswith(b'TZif'):
            raise ValueError('Unexpected compiled zone: ' + zone)
        files['zoneinfo/' + zone] = digest(data)
    if digest(json.dumps(files, sort_keys=True).encode()) != pin['output_sha256']:
        raise ValueError('Compiled timezone output differs from pinned recipe')
    manifest = {'pin': pin, 'files': files, 'zones': zones}
    manifest_path.write_text(json.dumps(manifest, indent=2) + '\n')
    return prepare(False)


def names():
    # Standalone bundle helpers use their adjacent catalogue without a build.
    bundled = Path(__file__).resolve().parent / 'config/timezones.json'
    if bundled.is_file():
        return json.loads(bundled.read_text())
    return prepare(False)[1]['zones']


if __name__ == '__main__':
    cache, manifest = prepare(True)
    print('Timezone database verified:', manifest['pin']['version'], len(manifest['zones']), 'zones')
