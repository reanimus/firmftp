"""Private terminal input and exclusive reports for hardware FTP clients.

Protocol checks, unlock prompts and disposable-file ownership stay in each
client. Reserve the report before starting network work; keep even an empty or
partial report on interruption so a retry cannot silently replace evidence.
"""
from contextlib import contextmanager
import getpass
import ipaddress
import json
import os
from pathlib import Path
import sys
import warnings


def private_input(prompt):
    """Read without echo, refusing redirected input or getpass's echo fallback."""
    if not sys.stdin.isatty():
        raise ValueError('Use a local terminal for private prompts')
    with warnings.catch_warnings():
        warnings.simplefilter('error', getpass.GetPassWarning)
        return getpass.getpass(prompt)


def prompt_credentials():
    """Return IPv4, username and password; never print or record their values."""
    host = str(ipaddress.IPv4Address(private_input('Console IPv4 (hidden): ').strip()))
    user = private_input('FTP username (hidden): ')
    password = private_input('FTP password (hidden): ')
    # These clients also use curl's user:password representation. Keep its
    # delimiter unambiguous and reject FTP command/control injection up front.
    if any(ord(char) < 32 or ord(char) > 126 for char in user + password) or ':' in user:
        raise ValueError('Invalid credential input')
    return host, user, password


@contextmanager
def report_file(path, *, create_parents=True):
    """Exclusively reserve a private UTF-8 report and close it on every exit.

    Callers supply a local destination with trusted parent directories. Reject
    existing files and symlinks (including dangling ones); never unlink a failed
    run's evidence. This is not a defense against concurrent parent replacement.
    """
    path = Path(path)
    if path.is_symlink() or any(parent.is_symlink() for parent in path.parents):
        raise ValueError('Report path must not contain symlinks')
    if create_parents:
        path.parent.mkdir(parents=True, exist_ok=True)
    descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        output = os.fdopen(descriptor, 'w', encoding='utf-8')
    except BaseException:
        os.close(descriptor)
        raise
    with output:
        yield output


def save_report(output, report):
    """Flush/sync a complete result or checkpoint through the reserved handle.

    A checkpoint replaces only this run's previous contents. It is not an atomic
    replacement on power loss; I/O failures propagate instead of reporting PASS.
    """
    encoded = json.dumps(report, indent=2) + '\n'
    output.seek(0)
    output.write(encoded)
    output.truncate()
    output.flush()
    os.fsync(output.fileno())


def run_cli(main):
    """Run a client entry point without exposing private setup exception text."""
    try:
        return main()
    except (OSError, ValueError, getpass.GetPassWarning, EOFError, KeyboardInterrupt):
        print('Client setup/report I/O interrupted or failed; no private details '
              'printed. Use START safely.', file=sys.stderr)
        return 1
