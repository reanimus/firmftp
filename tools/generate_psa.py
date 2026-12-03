#!/usr/bin/env python3
"""Verify checked-in TF-PSA glue against the pinned upstream generators.

Maintenance-only: run with Python 3.9+, Jinja2 3.1.6 and jsonschema 4.25.1.
Normal builds use hash-verified generated files and need neither package.
No network access or upstream edits. Regenerate into a temporary directory and
compare exact bytes; upgrading the pin requires a reviewed manifest refresh.
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from dependencies import ROOT, check_checkout, digest


def verify(root=ROOT):
    root = Path(root)
    manifest = json.loads((root / 'libraries/tf-psa-generated.json').read_text())
    upstream = root / 'upstream/tf-psa-crypto'
    if not check_checkout(upstream, manifest['upstream_commit']):
        raise ValueError('Initialize the pinned TF-PSA submodule first')
    if not check_checkout(upstream / 'framework', manifest['framework_commit']):
        raise ValueError('Initialize the pinned TF-PSA framework first')
    with tempfile.TemporaryDirectory(prefix='firmftp-psa-') as temporary:
        for generator in manifest['generators']:
            subprocess.run([sys.executable, str(upstream / generator), temporary],
                           cwd=upstream, check=True)
        output = Path(temporary)
        if {p.name for p in output.iterdir()} != set(manifest['files']):
            raise ValueError('Unexpected TF-PSA generator output')
        for name, expected in manifest['files'].items():
            if (digest(output / name) != expected or
                    (output / name).read_bytes() !=
                    (root / 'libraries/tf-psa-generated' / name).read_bytes()):
                raise ValueError('TF-PSA regeneration mismatch: ' + name)


if __name__ == '__main__':
    verify()
    print('TF-PSA generated files reproduced from pinned upstream sources')
