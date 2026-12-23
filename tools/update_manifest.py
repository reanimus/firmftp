#!/usr/bin/env python3
"""Create the stable-release updater manifest from verified build artifacts."""
import argparse
import datetime
import hashlib
import json
from pathlib import Path
import re
from verify_firm import verify


def release_version(root):
    text = (Path(root) / 'include/release_version.h').read_text()
    match = re.search(r'^#define FIRMFTP_VERSION "((?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*))"$', text, re.M)
    if not match or any(int(n) > 0xffffffff for n in match[1].split('.')):
        raise ValueError('Invalid running release version')
    return match[1]


def release_date(root, today=None):
    """Return the header's release date; reject malformed or future dates.

    The updater refuses clocks earlier than this date (less one day), so a
    future value would disable updates for every console until it arrived.
    """
    text = (Path(root) / 'include/release_version.h').read_text()
    match = re.search(r'^#define FIRMFTP_RELEASE_DATE "([0-9]{4}-[0-9]{2}-[0-9]{2})"$', text, re.M)
    if not match:
        raise ValueError('Invalid release date')
    try:
        date = datetime.date.fromisoformat(match[1])
    except ValueError:
        raise ValueError('Invalid release date') from None
    today = today or datetime.datetime.now(datetime.timezone.utc).date()
    if date > today:
        raise ValueError('Release date is in the future')
    return date


def generate(root, tag, destination):
    root = Path(root)
    version = release_version(root)
    release_date(root)
    if tag != 'v' + version:
        raise ValueError('Stable release tag must match FIRMFTP_VERSION')
    build = root / 'build/release'
    verified = json.loads((build / 'verified.json').read_text())
    version_hash = hashlib.sha256((root / 'include/release_version.h').read_bytes()).hexdigest()
    if verified.get('input_hashes', {}).get('include/release_version.h') != version_hash:
        raise ValueError('Release version differs from the compiled build input')
    firm = build / 'firmftp.firm'
    digest = hashlib.sha256(firm.read_bytes()).hexdigest()
    if verified['artifacts'].get('firmftp.firm') != digest:
        raise ValueError('Release FIRM does not match build verification')
    verify(firm, build, require_timezone=True)
    if not 512 <= firm.stat().st_size <= 4 * 1024 * 1024 or firm.stat().st_size % 512:
        raise ValueError('Release exceeds updater limits')
    manifest = {'schema': 1, 'version': version, 'size': firm.stat().st_size, 'sha256': digest}
    # Exclusive publication; never silently change an already staged manifest.
    with Path(destination).open('x') as output:
        output.write(json.dumps(manifest, separators=(',', ':')) + '\n')
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tag', required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    generate(Path(__file__).resolve().parents[1], args.tag, args.output)


if __name__ == '__main__':
    main()
