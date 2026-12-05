#!/usr/bin/env python3
"""Prepare exact, patched library subsets offline; never fetch or edit submodules.

The selected files also form a complete offline source distribution. Builds
accept that distribution without Git, but reject changed materialized files.
"""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def safe(root, name):
    parts = PurePosixPath(name).parts
    if not parts or PurePosixPath(name).is_absolute() or any(p in ('.', '..') for p in parts):
        raise ValueError('Invalid dependency path')
    path = root
    for part in parts:
        path = path / part
        if path.is_symlink():
            raise ValueError('Dependency symlink refused: ' + name)
    return path


def git(repo, *args):
    return subprocess.check_output(['git', '-c', 'safe.directory=' + str(repo.resolve()),
                                    '-C', str(repo), *args], text=True).strip()


def check_checkout(repo, commit):
    if not (repo / '.git').exists():
        return False
    if git(repo, 'rev-parse', 'HEAD') != commit:
        raise ValueError('Wrong submodule revision: ' + str(repo))
    if git(repo, 'status', '--porcelain', '--untracked-files=no'):
        raise ValueError('Modified submodule: ' + str(repo) + '; keep local changes in patches/')
    return True


def prepare(root=ROOT, verify_source=False):
    root = Path(root)
    recipe = json.loads((root / 'libraries/dependencies.json').read_text())
    pins = json.loads((root / 'dependencies.json').read_text())
    if 'mbedtls' in pins:
        generated = json.loads((root / 'libraries/mbedtls-generated.json').read_text())
        if generated['upstream_commit'] != pins['mbedtls']['commit']:
            raise ValueError('Mbed TLS generated headers belong to another pin')
        folder = root / 'libraries/mbedtls-generated'
        if {p.name for p in folder.iterdir()} != set(generated['files']):
            raise ValueError('Unexpected Mbed TLS generated headers')
        for name, expected in generated['files'].items():
            if digest(safe(folder, name)) != expected:
                raise ValueError('Modified Mbed TLS generated header')
    generated_manifest = root / 'libraries/tf-psa-generated.json'
    if 'tf_psa_crypto' in pins:
        generated = json.loads(generated_manifest.read_text())
        if generated['upstream_commit'] != pins['tf_psa_crypto']['commit']:
            raise ValueError('TF-PSA generated files belong to a different pin')
        generated_dir = root / 'libraries/tf-psa-generated'
        actual = {p.name for p in generated_dir.iterdir() if p.name != '.DS_Store'}
        if actual != set(generated['files']):
            raise ValueError('Unexpected or missing TF-PSA generated files')
        for name, expected_hash in generated['files'].items():
            if digest(safe(generated_dir, name)) != expected_hash:
                raise ValueError('Modified TF-PSA generated file: ' + name)
    if recipe.get('schema') != 1:
        raise ValueError('Unsupported dependency recipe')
    for name in ('ctr_firm_builder', 'dma330as'):
        if name in pins:
            check_checkout(safe(root, 'upstream/' + name), pins[name]['commit'])
    prepared = 0
    for entry in recipe['libraries']:
        dest = safe(root, 'libraries/' + entry['name'])
        upstream = safe(root, entry['upstream'])
        inventory = json.loads(safe(root, entry['inventory']).read_text())
        original = inventory.get('files', inventory)
        expected = dict(original)
        if not set(entry['patched_files']).issubset(expected):
            raise ValueError('Patched file absent from upstream inventory')
        expected.update(entry['patched_files'])
        for name, value in expected.items():
            safe(dest, name)
            if len(value) != 64 or any(c not in '0123456789abcdef' for c in value):
                raise ValueError('Invalid dependency digest')
        patches = []
        for name, value in entry['patches'].items():
            patch = safe(root, name)
            if digest(patch) != value:
                raise ValueError('Patch changed; update the preparation recipe: ' + name)
            patches.append(patch)
        available = check_checkout(upstream, pins[entry['dependency']]['commit'])
        if entry['name'] == 'libn3ds' and available:
            available = check_checkout(upstream / 'libraries/fatfs', pins['fatfs']['commit'])
        present = {str(p.relative_to(dest)) for p in dest.rglob('*')
                   if (p.is_file() or p.is_symlink()) and p.name != '.DS_Store'} if dest.exists() else set()
        if present - set(expected):
            raise ValueError('Unexpected generated dependency file: ' + str(dest))
        for name in present:
            if digest(safe(dest, name)) != expected[name]:
                raise ValueError('Modified generated dependency: ' + str(dest / name) +
                                 '; preserve edits as a patch and move this copy aside before regenerating')
        missing = set(expected) - present
        if not missing and not verify_source:
            continue  # Complete, hash-verified offline source export/cache.
        if not available:
            raise ValueError('Dependency sources missing. Run git submodule update --init --recursive, then make deps')
        with tempfile.TemporaryDirectory(prefix='firmftp-deps-') as tmp:
            stage = Path(tmp)
            for name, value in original.items():
                source = safe(upstream, name)
                if not source.is_file() or digest(source) != value:
                    raise ValueError('Upstream file hash mismatch: ' + str(source))
                target = safe(stage, name)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source, target)
            for patch in patches:
                subprocess.run(['git', '-C', str(stage), 'apply', '--check', str(patch.resolve())], check=True)
                subprocess.run(['git', '-C', str(stage), 'apply', str(patch.resolve())], check=True)
            actual = {str(p.relative_to(stage)) for p in stage.rglob('*') if p.is_file()}
            if actual != set(expected) or any(digest(safe(stage, n)) != h for n, h in expected.items()):
                raise ValueError('Patched dependency does not match recorded build inputs: ' + entry['name'])
            # Existing files were checked above; add missing files only. Never
            # erase an edited source tree to hide a mismatch or failed patch.
            for name in sorted(missing):
                target = safe(dest, name)
                target.parent.mkdir(parents=True, exist_ok=True)
                with target.open('xb') as out:
                    out.write((stage / name).read_bytes())
            prepared += len(missing)
    return prepared


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--verify-source', action='store_true', help='Reproduce every selected file from clean pinned submodules and patches')
    args = parser.parse_args()
    try:
        print('Dependencies verified; prepared', prepare(verify_source=args.verify_source), 'files')
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        parser.exit(1, 'DEPENDENCY ERROR: ' + str(exc) + '\n')
