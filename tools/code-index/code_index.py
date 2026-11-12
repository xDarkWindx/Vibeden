#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Keeps docs/code-index.md in step with the files this project wrote (AGENTS.md 6, "Procure antes de construir").

A file is ours when its SPDX header says "Vibeden contributors". Every such file under src/ and tools/ must appear in the
index as a backticked path, and every backticked path of the index must exist.

Usage:
  python3 -I tools/code-index/code_index.py --check      # exit 1 and list the problems
  python3 -I tools/code-index/code_index.py --skeleton   # table rows for the files missing from the index
"""
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
INDEX = os.path.join(ROOT, 'docs', 'code-index.md')
MARK = 'Vibeden contributors'
SKIP_DIRS = ('corpus',)
PATH = re.compile(r'`((?:src|tools)/[^`\s]+)`')


def tracked_files():
    out = subprocess.run(['git', '-C', ROOT, 'ls-files', 'src', 'tools'], capture_output=True, text=True, check=True)
    return [line for line in out.stdout.splitlines() if not any(f'/{d}/' in line for d in SKIP_DIRS)]


def ours(path):
    try:
        with open(os.path.join(ROOT, path), encoding='utf-8', errors='replace') as handle:
            head = handle.read(600)
    except OSError:
        return False
    return MARK in head


def description(path):
    """The first comment or docstring line after the SPDX header, for the skeleton."""
    try:
        with open(os.path.join(ROOT, path), encoding='utf-8', errors='replace') as handle:
            lines = handle.read(4000).splitlines()
    except OSError:
        return ''
    for raw in lines:
        line = raw.strip()
        if not line or 'SPDX' in line or line.startswith('#!') or line.startswith('#pragma') or line.startswith('#include'):
            continue
        for prefix in ('///', '//', '#', '/*', '*', '"""', "'''"):
            if line.startswith(prefix):
                text = line[len(prefix):].strip().strip('*/').strip()
                if text:
                    return text[:160]
                break
        else:
            if line.startswith(('namespace', 'import', 'from', 'set ', 'usage', 'class', 'struct')):
                continue
            return ''
    return ''


def indexed_paths():
    with open(INDEX, encoding='utf-8') as handle:
        return set(PATH.findall(handle.read()))


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else '--check'
    files = [p for p in tracked_files() if ours(p)]
    indexed = indexed_paths() if os.path.exists(INDEX) else set()
    missing = sorted(p for p in files if p not in indexed)
    if mode == '--skeleton':
        for path in missing:
            print(f'| `{path}` | {description(path)} |')
        return 0
    stale = sorted(p for p in indexed if not os.path.exists(os.path.join(ROOT, p.rstrip('/'))))
    for path in missing:
        print(f'PROBLEM: {path} is ours (SPDX "{MARK}") and is not in docs/code-index.md')
    for path in stale:
        print(f'PROBLEM: docs/code-index.md names {path}, which does not exist')
    print(f'{len(files)} files of ours, {len(indexed)} paths in the index; {len(missing) + len(stale)} problem(s)')
    return 1 if missing or stale else 0


if __name__ == '__main__':
    sys.exit(main())
