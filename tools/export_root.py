"""Canonical bounded SD export roots; mirrors ftp_root() and native FAT checks."""
from pathlib import Path


def relative(value):
    if not isinstance(value, str) or not 4 <= len(value) < 112 or not value.startswith('sd:/') or not value.endswith('/'):
        raise ValueError('Export root must be a bounded canonical sd:/directory/ path')
    if value == 'sd:/':
        return ''
    parts = value[4:-1].split('/')
    for part in parts:
        if (not part or part in ('.', '..') or part[-1] in '. ' or
                any(ord(c) < 32 or ord(c) > 126 or c in '/:\\"*?<>|' for c in part)):
            raise ValueError('Invalid export root component')
    return '/'.join(parts)


def directory(sd_root, value):
    """Validate existing ancestors without following symlinks or short aliases.
    Missing directories are returned for explicit provisioning, not created here.
    """
    current = Path(sd_root)
    if current.is_symlink() or not current.is_dir():
        raise ValueError('Invalid SD root')
    parts=relative(value)
    for part in parts.split('/') if parts else []:
        candidate = current / part
        if candidate.is_symlink():
            raise ValueError('Export root contains a symlink')
        matches = [p for p in current.iterdir() if p.name.lower() == part.lower()] if current.is_dir() else []
        if len(matches) > 1:
            raise ValueError('Ambiguous export root component')
        if matches:
            candidate = matches[0]
            if candidate.is_symlink() or not candidate.is_dir():
                raise ValueError('Export root is not a directory')
        elif candidate.exists():
            raise ValueError('Export root uses a filesystem alias')
        current = candidate
    return current
