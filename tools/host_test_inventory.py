"""Check coverage and execution of the host runner's C command plan.

This module does not build or run tests. Test entry files use test_*.c; the few
non-test C files have explicit roles below so new files cannot escape inventory.
"""
from pathlib import Path

# These executables are driven by Python protocol tests, not invoked bare.
PYTHON_HELPERS = {
    'tests/host/https_transport.c': 'https-transport',
    'tests/host/tls_key_update.c': 'tls-key-update',
    'tests/host/ftp_posix.c': 'ftp-posix',
    'tests/host/stream_adapter.c': 'stream-adapter',
}
# Linked into network tests; has no standalone test entry point.
SUPPORT_SOURCES = {'tests/host/lwip_platform.c', 'tests/host/crypto_platform.c'}


def validate_commands(root, out, compiler, commands):
    """Return a JSON-ready inventory or raise ValueError before execution.

    Every discovered C test must be compiled, and each compiled test variant
    must be run after its build. Helper executables are the only run exemption.
    Compiler commands retain their target-specific flags and source ordering.
    """
    root, out = Path(root).resolve(), Path(out).resolve()
    discovered = {path.relative_to(root).as_posix()
                  for path in (root / 'tests/host').rglob('*.c')}
    tests = {path for path in discovered if Path(path).name.startswith('test_')}
    classified = tests | SUPPORT_SOURCES | PYTHON_HELPERS.keys()
    unknown = discovered - classified
    missing = classified - discovered
    if unknown or missing:
        raise ValueError(f'Unclassified C files: {sorted(unknown)}; '
                         f'missing inventory files: {sorted(missing)}')

    def absolute(value):
        path = Path(value)
        return (path if path.is_absolute() else root / path).resolve()

    targets = {}
    covered = set()
    support_used = set()
    helpers_built = set()
    for command in commands:
        if not command:
            raise ValueError('Empty host command')
        if command[0] != compiler:
            target = absolute(command[0])
            if target not in targets:
                raise ValueError(f'Test runs before its build or is unknown: {target}')
            if targets[target]['python_driven']:
                raise ValueError(f'Protocol helper cannot run without a Python client: {target}')
            targets[target]['runs'].append(list(command[1:]))
            continue

        if command.count('-o') != 1 or command[-2] != '-o':
            raise ValueError('Compiler command must end with one -o target')
        target = absolute(command[-1])
        if target.parent != out or target in targets:
            raise ValueError(f'Duplicate or misplaced host build target: {target}')
        if not {'-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                '-fno-omit-frame-pointer'} <= set(command):
            raise ValueError(f'Missing required sanitizer diagnostics: {target.name}')
        # The UI links the actual C++ ThorVG rasterizer, compiled separately.
        if target.suffix == '.o' and '-c' in command:
            if not target.name.startswith('thorvg-') or not any(
                    a.startswith('libraries/lvgl/src/libs/thorvg/') and a.endswith('.cpp')
                    for a in command):
                raise ValueError('Unexpected host support object')
            continue
        sources = set()
        for argument in command[1:-2]:
            if argument.endswith('.c'):
                path = absolute(argument)
                if path.is_relative_to(root / 'tests/host'):
                    sources.add(path.relative_to(root).as_posix())
        if sources - discovered:
            raise ValueError(f'Unknown host sources: {sorted(sources - discovered)}')
        entry = sources & (tests | PYTHON_HELPERS.keys())
        if len(entry) != 1:
            raise ValueError(f'Expected one test/helper entry in {target.name}: {sorted(entry)}')
        source = next(iter(entry))
        helper = source in PYTHON_HELPERS
        if helper:
            if target.name != PYTHON_HELPERS[source]:
                raise ValueError(f'Wrong target for Python helper: {source}')
            helpers_built.add(source)
        else:
            covered.add(source)
        support_used.update(sources & SUPPORT_SOURCES)
        targets[target] = {'source': source, 'target': target.name,
                           'python_driven': helper, 'runs': []}

    if tests - covered or PYTHON_HELPERS.keys() - helpers_built or SUPPORT_SOURCES - support_used:
        raise ValueError(f'Unbuilt C tests: {sorted(tests - covered)}; '
                         f'helpers: {sorted(PYTHON_HELPERS.keys() - helpers_built)}; '
                         f'support: {sorted(SUPPORT_SOURCES - support_used)}')
    unrun = [target.name for target, entry in targets.items()
             if not entry['python_driven'] and not entry['runs']]
    if unrun:
        raise ValueError(f'Compiled tests without execution: {unrun}')
    return list(targets.values())
