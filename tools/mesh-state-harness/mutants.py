#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutations of src/video_core/mesh_state.h (S15.37 S15-B4 tests): each one is compiled from a copy of the header with
# the real cases; it counts as killed only when a case fails by an assertion. The control must pass.
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[2]
header = root / 'src/video_core/mesh_state.h'
cases = root / 'src/tests/video_core/mesh_state.cpp'
MUTANTS = {
    'header out of the hash': ('std::array<std::uint32_t, 5 + HeaderWords> words{', 'std::array<std::uint32_t, 5> words{'),
    'has_header out of the hash': ('has_header ? 1U : 0U}', '0U}'),
    'refresh compares only the presence': ('|| (has_header && last.header != header)', ''),
    'stage out of the program hash': ('task ? 0x9e3779b97f4a7c15ULL', 'true ? 0x9e3779b97f4a7c15ULL'),
}


def build_and_run(text, work):
    inc = work / 'src/video_core'
    inc.mkdir(parents=True, exist_ok=True)
    (inc / 'mesh_state.h').write_text(text)
    binary = work / 'cases'
    compile = subprocess.run(['g++', '-std=c++20', '-O1', '-I', str(work / 'src'), str(cases), '-lCatch2Main',
                              '-lCatch2', '-o', str(binary)], capture_output=True, text=True)
    if compile.returncode != 0:
        return None, compile.stderr
    result = subprocess.run([str(binary), '[mesh-state]'], capture_output=True, text=True)
    return result.returncode, result.stdout + result.stderr


def main():
    text = header.read_text()
    with tempfile.TemporaryDirectory() as tmp:
        work = pathlib.Path(tmp)
        code, output = build_and_run(text, work)
        if code != 0:
            print(output[-2000:])
            print('control: FAILED')
            return 1
        print('control: passes')
        survivors = 0
        for name, (old, new) in MUTANTS.items():
            if text.count(old) != 1:
                print(f'{name}: pattern not found once')
                return 1
            # The hash mutation shrinks the array: the memcpy past it would be a build-time or UB error, so the header
            # words are dropped from the copy too.
            mutated = text.replace(old, new)
            if name == 'header out of the hash':
                mutated = mutated.replace('std::memcpy(words.data() + 5, header.data(), sizeof(header));', '')
            code, output = build_and_run(mutated, work)
            killed = code not in (None, 0) and 'with expansion' in output
            print(f'{name}: {"killed by assertion" if killed else "SURVIVED"}')
            survivors += 0 if killed else 1
        print(f'{len(MUTANTS) - survivors} of {len(MUTANTS)} killed')
        return 1 if survivors else 0


sys.exit(main())
