#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""The guard of docs/back-thread-split-plan.md 3.38: the statistics probes that still run at every level.

Since 3.38 a probe asks BackStats::Probes(group, level) with the cheapest report line it feeds; only the counters of the
basic lines and the alarms stay behind BackStats::Enabled() (on at every level). This keeps the list of those sites in
enabled-sites.tsv, each with its reason, and fails when a site appears that the table does not have (or a row names a
site that is gone), so that a new probe cannot slip into the basic level unseen.

A site is a line of code under src/ (src/tests/ left out; comments stripped) with:
  - BackStats::Enabled() (any qualification);
  - a bare Enabled() call in src/video_core/back_thread_stats.h, outside the definition of Enabled itself;
  - a ScopedSharedTime or ScopedTime built with one argument (the constructor that asks Enabled()).
It is keyed by its file and its text with the blanks squeezed; equal lines of a file are counted, and their reasons are
joined by '+' when they serve different lines.

Reasons (closed list, REASONS below): basic-line, basic-wait, policy-line, alarm, frame-stats, shader-builds, gate,
verify.

Usage:
  python3 -I tools/stats-sites/stats_sites.py --check   # exit 1 and list the problems
  python3 -I tools/stats-sites/stats_sites.py --write   # rewrite the table: rows kept with their reasons, new ones "?"
"""
import collections
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
TABLE = os.path.join(ROOT, 'tools', 'stats-sites', 'enabled-sites.tsv')
HEADER_FILE = 'src/video_core/back_thread_stats.h'
REASONS = {
    'basic-line': 'a counter of a basic report line (Back thread, Back thread waits, Vulkan worker, Split handoffs, '
                  'Video memory)',
    'basic-wait': 'a stamp around a wait or once per submission, frame or command, for a basic line',
    'policy-line': 'a counter of a basic line that prints only with its policy (acquire answer, GPU-written lists, '
                   'routes, render thread, memos, macro write batch, buffer commands, draw sides parallel)',
    'alarm': 'feeds an alarm, which prints its line at every level',
    'frame-stats': 'the frame CSV and the [FrameStats] lines, outside the report',
    'shader-builds': 'the [Shaders] slow lines, at every level',
    'gate': 'the machinery of the statistics itself (the report call, the gates, the timers of the basic lines)',
    'verify': 'a check of the part verify (it implies the statistics on), whatever the level',
}
CODE = re.compile(r'\.(h|hpp|cpp|inc)$')
ENABLED = re.compile(r'BackStats::Enabled\(\)')
BARE = re.compile(r'(?<![\w:.>])Enabled\(\)')
SCOPED = re.compile(r'\bScoped(?:Shared)?Time\b')
TIMER = re.compile(r'\bScoped(?:Shared)?Time\s+\w+\s*\{([^{};]*)\}')


def strip_comment(line):
    """The code of a line: everything before a // that is not inside a string literal."""
    quote = None
    for i, char in enumerate(line):
        if quote:
            if char == '\\':
                continue
            if char == quote and (i == 0 or line[i - 1] != '\\'):
                quote = None
        elif char in '"\'':
            quote = char
        elif line.startswith('//', i):
            return line[:i]
    return line


def squeeze(text):
    return ' '.join(text.split())


def sites_of(relative, text):
    """The sites of one file, as squeezed lines (repeated as often as they occur)."""
    found = []
    lines = text.splitlines()
    for number, raw in enumerate(lines):
        code = strip_comment(raw)
        hit = bool(ENABLED.search(code))
        if not hit and relative == HEADER_FILE and BARE.search(code) and 'bool Enabled()' not in code:
            hit = True
        if not hit and SCOPED.search(code):
            # A timer may span two lines: its braces open on this line and close on the next.
            joined = code if '}' in code or number + 1 >= len(lines) else code + ' ' + strip_comment(lines[number + 1])
            m = TIMER.search(joined)
            hit = bool(m and ',' not in m[1])
        if hit:
            found.append(squeeze(code))
    return found


def scan(root=ROOT):
    """{(file, squeezed line): count} over src/ without src/tests/."""
    counts = collections.Counter()
    base = os.path.join(root, 'src')
    for folder, dirs, files in os.walk(base):
        dirs[:] = sorted(d for d in dirs if not (folder == base and d == 'tests'))
        for name in sorted(files):
            if not CODE.search(name):
                continue
            path = os.path.join(folder, name)
            relative = os.path.relpath(path, root).replace(os.sep, '/')
            with open(path, encoding='utf-8', errors='replace') as handle:
                for site in sites_of(relative, handle.read()):
                    counts[(relative, site)] += 1
    return counts


def read_table(path=TABLE):
    """{(file, text): (count, reason, note)}; the header row and blank lines are skipped."""
    rows = {}
    if not os.path.exists(path):
        return rows
    with open(path, encoding='utf-8') as handle:
        for line in handle.read().splitlines():
            if not line.strip() or line.startswith('file\t'):
                continue
            parts = line.split('\t')
            while len(parts) < 5:
                parts.append('')
            relative, count, reason, text, note = parts[:5]
            rows[(relative, text)] = (int(count), reason, note)
    return rows


def check(root=ROOT, table=TABLE):
    """The problems, one line each (empty: the source and the table agree)."""
    problems = []
    found = scan(root)
    rows = read_table(table)
    for key, count in sorted(found.items()):
        if key not in rows:
            problems.append(f'PROBLEM: {key[0]}: a site at every level not in the table ({count}x): {key[1]}')
        elif rows[key][0] != count:
            problems.append(f'PROBLEM: {key[0]}: {count} sites, the table says {rows[key][0]}: {key[1]}')
    for key, (count, reason, _) in sorted(rows.items()):
        if key not in found:
            problems.append(f'PROBLEM: {key[0]}: a row of the table names a site that is gone: {key[1]}')
        # Equal lines of one file may serve different lines of the report: their reasons joined by '+'.
        if not reason or any(part not in REASONS for part in reason.split('+')):
            problems.append(f'PROBLEM: {key[0]}: reason "{reason}" is not one of {", ".join(REASONS)} (or several '
                            f'joined by +): {key[1]}')
    return problems


def write(root=ROOT, table=TABLE):
    found = scan(root)
    rows = read_table(table)
    with open(table, 'w', encoding='utf-8') as handle:
        handle.write('file\tcount\treason\tsite\tnote\n')
        for key, count in sorted(found.items()):
            _, reason, note = rows.get(key, (count, '?', ''))
            handle.write(f'{key[0]}\t{count}\t{reason}\t{key[1]}\t{note}\n')


def main(argv):
    if argv == ['--check']:
        problems = check()
        for problem in problems:
            print(problem)
        total = sum(scan().values())
        print(f'stats-sites: {total} sites at every level, {len(problems)} problem(s)')
        return 1 if problems else 0
    if argv == ['--write']:
        write()
        return 0
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
