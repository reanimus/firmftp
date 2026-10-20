#!/usr/bin/env python3
"""Refresh exact payload cleanup identities from local bundles, before rebuilding."""
import argparse
import hashlib
import json
from pathlib import Path
import re

BUILD_ID = re.compile(r'firmftp-(?:m[0-6]-)?(?:debug|release)-[0-9a-f]{12}')


def verified_payload(bundle):
    manifest_path = bundle / 'manifest.json'
    if bundle.is_symlink() or manifest_path.is_symlink():
        raise ValueError('Refusing symlinked bundle: ' + str(bundle))
    manifest = json.loads(manifest_path.read_text())
    build_id = manifest['build_id']
    if not BUILD_ID.fullmatch(build_id) or build_id != bundle.name:
        raise ValueError('Invalid bundle identity: ' + str(bundle))
    names = [name for name in manifest['artifacts'] if name.endswith('.firm')]
    if len(names) != 1 or Path(names[0]).name != names[0]:
        raise ValueError('Expected one local FIRM member: ' + str(bundle))
    payload = bundle / names[0]
    if payload.is_symlink() or not payload.is_file() or not 512 <= payload.stat().st_size <= 4*1024*1024:
        raise ValueError('Invalid FIRM member: ' + str(payload))
    data = payload.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    validation = manifest['validation']
    if (data[:4] != b'FIRM' or len(data) != validation['bytes'] or
            digest != validation['sha256'] or digest != manifest['artifacts'][names[0]] or
            digest != manifest['bundle_files'][names[0]]):
        raise ValueError('FIRM hash/size mismatch: ' + str(payload))
    return dict(filename=build_id+'.firm', bytes=len(data), sha256=digest, role='retired')


def refreshed_history(bundles, history):
    if bundles.is_symlink() or not bundles.is_dir() or history.is_symlink():
        raise ValueError('Use regular history and bundle directories')
    current = json.loads(history.read_text())
    if current.get('schema') != 'firmftp-payload-history-v1':
        raise ValueError('Invalid history schema')
    entries = {}
    for item in current['payloads']:
        name = item['filename']
        if (set(item) != {'filename','bytes','sha256','role'} or
                not name.endswith('.firm') or not BUILD_ID.fullmatch(name[:-5]) or
                name in entries or item['role'] not in ('retired','rollback') or
                type(item['bytes']) is not int or not 0 < item['bytes'] <= 4*1024*1024 or
                not re.fullmatch(r'[0-9a-f]{64}', item['sha256'])):
            raise ValueError('Invalid history entry')
        entries[name] = item
    for path in sorted(bundles.glob('firmftp-*/manifest.json')):
        item = verified_payload(path.parent)
        old = entries.get(item['filename'])
        if old and (old['bytes'], old['sha256']) != (item['bytes'], item['sha256']):
            raise ValueError('Conflicting historical identity: ' + item['filename'])
        if not old:
            entries[item['filename']] = item
    current['payloads'] = list(entries.values())
    data = json.dumps(current, indent=2)+'\n'
    if len(entries) > 128 or len(data.encode()) > 16384:
        raise ValueError('History exceeds deployment bounds; explicitly archive obsolete entries first')
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundles', type=Path, required=True)
    parser.add_argument('--history', type=Path, required=True)
    parser.add_argument('--write', action='store_true', help='Update the specified history; otherwise only report')
    args = parser.parse_args()
    data = refreshed_history(args.bundles, args.history)
    if args.write:
        args.history.write_text(data)
    print(('Updated' if args.write else 'Verified') + ' history: ' +
          str(len(json.loads(data)['payloads'])) + ' exact payload identities')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise SystemExit('HISTORY REFUSED: ' + str(error))
