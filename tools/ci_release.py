#!/usr/bin/env python3
"""Reuse exact-commit CI builds for tag publication; never select PR artifacts."""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import time
import urllib.parse
import urllib.request
import zipfile

WORKFLOW = '.github/workflows/build.yml'
ARTIFACT = 'verified-release'
ROOT = Path(__file__).resolve().parents[1]


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def stale_release_date(date, today=None, limit_days=30):
    """Describe a release date that was not refreshed for this tag, or None.

    An old date only weakens the updater's clock floor, so publication
    continues with a visible warning rather than failing a pushed tag.
    """
    today = today or datetime.datetime.now(datetime.timezone.utc).date()
    age = (today - date).days
    if age <= limit_days:
        return None
    return ('FIRMFTP_RELEASE_DATE is %d days old; set it with the version so '
            'the updater rejects older clocks' % age)


def stage(root, destination):
    # Imported only by the native build job. Publication needs no compiler/ELFs.
    from package import checked_manifest
    from update_manifest import generate, release_version
    root, destination = Path(root), Path(destination)
    version = release_version(root)
    files = {}
    revision = None
    for mode in ('debug', 'release'):
        out, manifest = checked_manifest(mode)
        if manifest.get('dirty') or not re.fullmatch('[0-9a-f]{40}', manifest['source_revision']):
            raise ValueError('Release candidates require a clean committed build')
        if revision is not None and revision != manifest['source_revision']:
            raise ValueError('Debug/release revisions differ')
        revision = manifest['source_revision']
        archive = root / 'dist' / (manifest['build_id'] + '.zip')
        with zipfile.ZipFile(archive) as bundle:
            packaged = json.loads(bundle.read('manifest.json'))
            if any(packaged.get(k) != manifest.get(k) for k in
                   ('build_id', 'build_input_sha256', 'source_revision', 'artifacts')):
                raise ValueError('Bundle differs from verified build')
            if hashlib.sha256(bundle.read('firmftp.firm')).hexdigest() != manifest['artifacts']['firmftp.firm']:
                raise ValueError('Bundle FIRM differs from verified build')
        files[archive.name] = archive
        if mode == 'release':
            files['firmftp.firm'] = out / 'firmftp.firm'
    destination.mkdir(parents=True, exist_ok=False)
    files['RELEASE_NOTES.md'] = root / 'docs/RELEASE-NOTES.md'
    for name, path in files.items():
        shutil.copyfile(path, destination / name)
    generate(root, 'v' + version, destination / 'update.json')
    record = {'schema': 1, 'commit': revision, 'version': version,
              'files': {p.name: digest(p) for p in destination.iterdir()}}
    (destination / 'candidate.json').write_text(json.dumps(record, indent=2) + '\n')


def prepare(candidate, destination, commit, tag, version):
    """Check downloaded inventory and version before creating public assets."""
    candidate, destination = Path(candidate), Path(destination)
    if not re.fullmatch('v' + re.escape(version) + r'(-[A-Za-z0-9][A-Za-z0-9.-]*)?', tag):
        raise ValueError('Tag differs from compiled version')
    record = json.loads((candidate / 'candidate.json').read_text())
    if record.get('schema') != 1 or record.get('commit') != commit or record.get('version') != version:
        raise ValueError('Candidate commit/version mismatch')
    inventory = record.get('files', {})
    required = {'firmftp.firm', 'update.json', 'RELEASE_NOTES.md'}
    bundles = {name for name in inventory if re.fullmatch(r'firmftp-(debug|release)-[0-9a-f]{12}\.zip', name)}
    if (len(bundles) != 2 or not any(n.startswith('firmftp-debug-') for n in bundles)
            or not any(n.startswith('firmftp-release-') for n in bundles)
            or set(inventory) != required | bundles):
        raise ValueError('Unexpected candidate inventory')
    if {p.name for p in candidate.iterdir()} != set(inventory) | {'candidate.json'}:
        raise ValueError('Unexpected candidate files')
    for name, expected in inventory.items():
        path = candidate / name
        if path.is_symlink() or not path.is_file() or digest(path) != expected:
            raise ValueError('Candidate checksum mismatch: ' + name)
    update = json.loads((candidate / 'update.json').read_text())
    if update != {'schema': 1, 'version': version,
                  'size': (candidate / 'firmftp.firm').stat().st_size,
                  'sha256': inventory['firmftp.firm']}:
        raise ValueError('Updater manifest differs from candidate')
    destination.mkdir(parents=True, exist_ok=False)
    for name in inventory:
        if name == 'update.json' and '-' in tag:
            continue
        target = 'firmftp-' + tag + '.firm' if name == 'firmftp.firm' else name
        shutil.copyfile(candidate / name, destination / target)
    sums = [digest(p) + '  ' + p.name for p in sorted(destination.iterdir())
            if p.name != 'RELEASE_NOTES.md']
    (destination / 'SHA256SUMS').write_text('\n'.join(sums) + '\n')


def trusted_runs(runs, repository, commit):
    return sorted((r for r in runs if r.get('head_sha') == commit
                   and r.get('path') == WORKFLOW
                   and r.get('event') in ('push', 'workflow_dispatch')
                   and r.get('head_repository', {}).get('full_name') == repository),
                  key=lambda r: r['id'], reverse=True)


def select_run(api, repository, commit, tag, *, timeout=2700, now=time.monotonic,
               sleep=time.sleep, report=print):
    """Wait for an existing build, or dispatch once if none has reusable output.

    A failed build is an error, not permission to publish or bypass validation.
    Grace time lets an atomic branch/tag push register its branch run first.
    """
    started = now()
    dispatched = False
    while now() - started < timeout:
        query = urllib.parse.urlencode({'head_sha': commit, 'per_page': 100})
        runs = trusted_runs(api('GET', 'actions/workflows/build.yml/runs?' + query)['workflow_runs'], repository, commit)
        # Prefer the newest eligible run; do not hide a failed rerun by falling
        # back to an older success. Artifact expiration permits a fresh build.
        if runs:
            run = runs[0]
            if run['status'] != 'completed':
                report('Waiting for build run ' + str(run['id']), flush=True)
            elif run['conclusion'] != 'success':
                raise ValueError('Build failed/cancelled; fix or rerun build ' + str(run['id']))
            else:
                artifacts = api('GET', 'actions/runs/%s/artifacts?per_page=100' % run['id'])['artifacts']
                if any(a['name'] == ARTIFACT and not a['expired'] for a in artifacts):
                    return run['id']
                if not dispatched and now() - started >= 90:
                    api('POST', 'actions/workflows/build.yml/dispatches', {'ref': tag})
                    dispatched = True
                    report('Requested a fresh build: candidate artifact absent/expired', flush=True)
        elif not dispatched and now() - started >= 90:
            api('POST', 'actions/workflows/build.yml/dispatches', {'ref': tag})
            dispatched = True
            report('Requested a build for tag ' + tag, flush=True)
        sleep(20)
    raise ValueError('Timed out waiting for a verified build; rerun publication after CI completes')


def github_api(repository):
    if not re.fullmatch(r'[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+', repository):
        raise ValueError('Invalid repository')
    token = os.environ['GH_TOKEN']
    def call(method, path, payload=None):
        request = urllib.request.Request('https://api.github.com/repos/' + repository + '/' + path,
            data=None if payload is None else json.dumps(payload).encode(), method=method,
            headers={'Authorization': 'Bearer ' + token, 'Accept': 'application/vnd.github+json',
                     'Content-Type': 'application/json', 'User-Agent': 'firmftp-release'})
        with urllib.request.urlopen(request, timeout=30) as response:
            content = response.read()
            return json.loads(content) if content else None
    return call


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('stage', 'select', 'prepare'))
    parser.add_argument('--candidate', type=Path, default=Path('build/release-candidate'))
    parser.add_argument('--output', type=Path, default=Path('build/release-assets'))
    parser.add_argument('--commit')
    parser.add_argument('--tag')
    args = parser.parse_args()
    if args.command == 'stage':
        stage(ROOT, args.candidate)
    else:
        if not args.commit or not re.fullmatch('[0-9a-f]{40}', args.commit):
            parser.error('A full commit SHA is required')
        from update_manifest import release_date, release_version
        version = release_version(ROOT)
        if not args.tag or not re.fullmatch('v' + re.escape(version) + r'(-[A-Za-z0-9][A-Za-z0-9.-]*)?', args.tag):
            parser.error('Tag must match the checked-out release version')
        warning = stale_release_date(release_date(ROOT))
        if warning:
            print('::warning file=include/release_version.h::' + warning)
        if args.command == 'prepare':
            prepare(args.candidate, args.output, args.commit, args.tag, version)
        else:
            repo = os.environ['GITHUB_REPOSITORY']
            run = select_run(github_api(repo), repo, args.commit, args.tag)
            with open(os.environ['GITHUB_OUTPUT'], 'a') as output:
                output.write('run_id=%s\n' % run)


if __name__ == '__main__':
    main()
