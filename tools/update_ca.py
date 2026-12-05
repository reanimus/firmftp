#!/usr/bin/env python3
"""Generate the offline updater trust bundle from checked, public CA inputs."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def generate(root=ROOT):
    root = Path(root)
    data = (root / 'config/update-ca.pem').read_bytes()
    pin = json.loads((root / 'config/update-ca.json').read_text())
    if hashlib.sha256(data).hexdigest() != pin['selected_sha256']:
        raise ValueError('Updater trust bundle changed without a reviewed pin')
    target = root / 'build/generated/update_ca.h'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text('/* Generated Mozilla CA data; MPL-2.0, licenses/update-ca.txt. */\n'
                      'static const char update_ca_pem[] =\n' +
                      ''.join('  ' + json.dumps(line + '\n') + '\n' for line in data.decode('ascii').splitlines()) + ';\n')


if __name__ == '__main__':
    generate()
