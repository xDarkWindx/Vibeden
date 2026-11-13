# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compares the IR two translators gave for the same dumped programs (drv.cpp output) and groups the differences.

Usage: python3 -I compare.py <ours dir> <reference dir> <work dir>

Per program, both dumps are normalized: Identity instructions are replaced by their operand, the addresses and use
counts go, the flags sidecar is appended to its line (image instructions with the descriptor they name, not its
index), and every value is named by a hash of its opcode and operands, so an inserted instruction does not rename
everything after it. A "shape" file then erases the value names: diffing the shapes shows which instructions differ,
not the cascade of renamed operands. Hunks of the shape diffs are grouped across programs and printed most frequent
first; a group whose every line matches one of FORM is marked as form only (same value, other instructions), with the
reason. Everything else is a candidate VALUE difference: read both sides before calling it one (AGENTS 5.4).
Outputs in <work dir>: <stem>.o/.r (normalized), <stem>.sdiff, hunks.txt (every group), summary on stdout.
"""
import collections
import hashlib
import os
import re
import subprocess
import sys

LINE = re.compile(r'^\[([0-9a-f]+)\]\s+(?:(%\d+)\s*=\s*)?(.*?)(?: \(uses: \d+\))?$')
VALUE = re.compile(r'%\d+')

# Known form-only differences between our translator and Frizti/Fritchii fritchii-v5.8.4 (docs/native-shader-gaps.md
# S15.71, S15.73): each is (pattern every line of the hunk matches, why the value is the same).
FORM = [
    (re.compile(r'^[-+](BitFieldUExtract|IMul32|IAdd32|ShiftLeftLogical32|ShiftRightLogical32) '),
     'XMAD sequences the reference folds into IMul32 (products by 0 and 1)'),
    (re.compile(r'^[-+]Phi \[.*\{flags=20\}$'),
     'U1 phis: ConditionalPhi::Fold (ours) folds predicates proven constant on every path'),
    (re.compile(r'^[-+]SetAttribute (VprsTableIndex|<reserved attribute 23>), '),
     'the same output attribute 23, named by us; neither backend writes it'),
    (re.compile(r'^[-+](Load|Write)Storage(U8|S8|U16|S16|32|64|128) #\d+, %(, %)?$'),
     'storage buffer index: the reference lists one buffer several times and uses a later copy'),
    (re.compile(r'^\+BitwiseAnd32 %, #16777215$'),
     'exact U32 to F32: the reference masks to 24 bits on the branch where the value already fits in 24'),
]


def load_flags(path):
    flags = {}
    if os.path.exists(path):
        with open(path) as file:
            for line in file:
                key, _, rest = line.rstrip('\n').partition(' ')
                flags[key.lstrip('0')] = rest
    return flags


def normalize(path):
    flags = load_flags(path[:-3] + '.flags')
    rows, alias = [], {}
    with open(path) as file:
        for raw in file:
            raw = raw.rstrip('\n')
            match = LINE.match(raw)
            if not match:
                rows.append((raw,))
                continue
            address, dst, body = match.groups()
            if dst and body.startswith('Identity '):
                alias[dst] = body[len('Identity '):].strip()
                continue
            rows.append((dst, body, flags.get(address.lstrip('0'))))

    def resolve(value):
        for _ in range(10000):
            if value not in alias:
                break
            value = alias[value]
        return value

    names, seen = {}, collections.Counter()

    def render(body, flag, forward):
        def operand(match):
            value = resolve(match.group(0))
            if not value.startswith('%'):
                return value
            return names.get(value, forward if forward else value)
        text = VALUE.sub(operand, body)
        return text + ('  {' + flag + '}' if flag else '')

    # First pass names values in definition order (operands defined later, as loop phi inputs, are "fwd");
    # the second prints every operand by name.
    for row in rows:
        if len(row) == 3 and row[0]:
            digest = hashlib.sha1(render(row[1], row[2], 'fwd').encode()).hexdigest()[:6]
            names[row[0]] = '%' + digest + ('' if seen[digest] == 0 else '_' + str(seen[digest]))
            seen[digest] += 1
    out = []
    for row in rows:
        if len(row) == 1:
            out.append(row[0])
        else:
            dst, body, flag = row
            out.append((names[dst] + ' = ' if dst else '') + render(body, flag, None))
    return out


def shape(lines):
    return [re.sub(r'^% = ', '', re.sub(r'%[0-9a-f_]+', '%', line)) for line in lines]


def descriptors(path):
    """The descriptor lines of an .info file, sorted, without our buffer-table field (the reference has no such)."""
    if not os.path.exists(path):
        return []
    with open(path) as file:
        lines = [re.sub(r' buffer_table \d', '', line.rstrip('\n')) for line in file]
    return sorted(line for line in lines if not line.startswith(('missing_cbuf', 'stage')))


def main():
    ours, ref, work = sys.argv[1:4]
    info_groups, info_programs = collections.Counter(), collections.defaultdict(set)
    os.makedirs(work, exist_ok=True)
    groups, programs = collections.Counter(), collections.defaultdict(set)
    same = differ = 0
    only = []
    for name in sorted(os.listdir(ours)):
        if not name.endswith('.ir'):
            continue
        stem = name[:-3]
        if not os.path.exists(os.path.join(ref, name)):
            only.append(stem)
            continue
        da, db = descriptors(os.path.join(ours, stem + '.info')), descriptors(os.path.join(ref, stem + '.info'))
        if da != db:
            key = '\n'.join(['-' + line for line in da if line not in db] + ['+' + line for line in db if line not in da])
            info_groups[key] += 1
            info_programs[key].add(stem)
        a, b = normalize(os.path.join(ours, name)), normalize(os.path.join(ref, name))
        if a == b:
            same += 1
            continue
        differ += 1
        for suffix, lines in (('.o', a), ('.r', b), ('.so', shape(a)), ('.sr', shape(b))):
            with open(os.path.join(work, stem + suffix), 'w') as file:
                file.write('\n'.join(lines) + '\n')
        diff = subprocess.run(['diff', '-U0', os.path.join(work, stem + '.so'), os.path.join(work, stem + '.sr')],
                              capture_output=True, text=True).stdout
        with open(os.path.join(work, stem + '.sdiff'), 'w') as file:
            file.write(diff)
        hunk = []
        for line in diff.split('\n')[2:] + ['@@']:
            if line.startswith('@@'):
                if hunk:
                    key = '\n'.join(hunk)
                    groups[key] += 1
                    programs[key].add(stem)
                hunk = []
            elif line[:1] in ('+', '-') and line not in ('+', '-'):
                # A blank line added or removed is a block separator, not an instruction.
                hunk.append(line)
    value_groups = 0
    with open(os.path.join(work, 'hunks.txt'), 'w') as file:
        for key, count in groups.most_common():
            lines = key.split('\n')
            reasons = set()
            for line in lines:
                reason = next((why for pattern, why in FORM if pattern.search(line)), None)
                reasons.add(reason)
            form = None not in reasons
            value_groups += 0 if form else 1
            label = 'FORM (' + '; '.join(sorted(reasons)) + ')' if form else 'CHECK'
            file.write('=== %s: %d hunks in %d programs, e.g. %s\n%s\n' %
                       (label, count, len(programs[key]), sorted(programs[key])[0], key))
    print('programs: %d identical, %d differ, %d only ours' % (same, differ, len(only)))
    with open(os.path.join(work, 'descriptors.txt'), 'w') as file:
        for key, count in info_groups.most_common():
            file.write('=== %d programs, e.g. %s\n%s\n' % (count, sorted(info_programs[key])[0], key))
    print('descriptor differences: %d programs in %d groups, in %s' %
          (sum(info_groups.values()), len(info_groups), os.path.join(work, 'descriptors.txt')))
    print('hunk groups: %d, of which %d not known form (CHECK); all in %s' %
          (len(groups), value_groups, os.path.join(work, 'hunks.txt')))
    shown = 0
    for key, count in groups.most_common():
        lines = key.split('\n')
        if all(any(pattern.search(line) for pattern, _ in FORM) for line in lines):
            continue
        print('--- CHECK: %d hunks in %d programs, e.g. %s' % (count, len(programs[key]), sorted(programs[key])[0]))
        print('\n'.join(lines[:8]) + ('\n...' if len(lines) > 8 else ''))
        shown += 1
        if shown == 25:
            print('(more in hunks.txt)')
            break


if __name__ == '__main__':
    main()
