#!/usr/bin/env python3
"""Format project-owned C/C++ only, without touching upstream or generated files."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
FORMAT_VERSION = "23.1.3"
EXCLUDED = {
    "source/wpa_port/ff_wpa_os_helpers.c",
    "tests/host/auth_vectors.h",
    "tests/host/group_vectors.h",
    "tests/host/key_vectors.h",
    "tests/host/ip_fixtures.h",
}


def source_files(root=ROOT):
    paths = []
    for folder in ("source", "include", "tests/host"):
        for path in (root / folder).rglob("*"):
            if path.suffix not in (".c", ".h", ".cc", ".cpp", ".hpp"):
                continue
            relative = path.relative_to(root).as_posix()
            if relative in EXCLUDED or relative.startswith("source/wpa_upstream/"):
                continue
            if path.is_symlink() or any(parent.is_symlink() for parent in path.parents):
                raise ValueError("Refusing symlink source: " + relative)
            if path.is_file():
                paths.append(path)
    return sorted(paths)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="Fail on formatting drift")
    mode.add_argument("--write", action="store_true", help="Format owned files in place")
    args = parser.parse_args(argv)
    try:
        command = os.environ.get("CLANG_FORMAT", "clang-format")
        executable = shutil.which(command)
        if executable is None:
            raise ValueError("clang-format is missing; see docs/CODING_STYLE.md")
        version = subprocess.check_output([executable, "--version"], text=True)
        match = re.search(r"clang-format version (\d+\.\d+\.\d+)", version)
        if not match or match.group(1) != FORMAT_VERSION:
            raise ValueError("Use clang-format " + FORMAT_VERSION +
                             " (select its executable with CLANG_FORMAT)")
        paths = source_files()
        flags = ["--dry-run", "--Werror"] if args.check else ["-i"]
        subprocess.run([executable, "--style=file", *flags,
                        *[str(path.relative_to(ROOT)) for path in paths]],
                       cwd=ROOT, check=True)
        print(("Checked" if args.check else "Formatted") +
              " {} project-owned C/C++ files".format(len(paths)))
        return 0
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print("FORMAT ERROR: " + str(error), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
