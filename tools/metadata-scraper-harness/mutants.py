#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutations of the metadata scraper (8.24): each must fail cases of run.sh's suite; the unmutated
control must pass. `mutants.py [name ...]` runs only the named ones. Builds at -O0 against a copy
of src/frontend_common/metadata_scraper, with the rest of src/ linked in."""
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
SCRAPER = ROOT / 'src/frontend_common/metadata_scraper'
OUT = Path(os.environ.get('METADATA_SCRAPER_OUT', '/tmp/metadata-scraper-harness')) / 'mutants'
CXX = os.environ.get('CXX', 'g++')
JSON = os.environ.get('JSON_INCLUDE', '/usr/include')
SOURCES = ['text.cpp', 'metadata_writer.cpp', 'image.cpp', 'screenscraper.cpp', 'thegamesdb.cpp',
           'scraper.cpp']

# (name, file, old, new)
MUTATIONS = [
    ('ss-rating-scale', 'screenscraper.cpp', '/ 20.0', '/ 10.0'),
    ('ss-region-order', 'screenscraper.cpp', '{"wor", "us", "eu", "ss", "jp"}',
     '{"wor", "jp", "eu", "ss", "us"}'),
    ('ss-no-maxwidth', 'screenscraper.cpp', 'url += "maxwidth=4096&maxheight=4096";', ''),
    ('ss-limit-430', 'screenscraper.cpp', 'case 430:', 'case 4300:'),
    ('ss-no-pause', 'screenscraper.cpp', 'if (since < pause) {', 'if (false) {'),
    ('ss-quota-ignored', 'screenscraper.cpp', '*per_day > 0 && *today >= *per_day', 'false'),
    ('tgdb-allowance', 'thegamesdb.cpp', '*remaining <= 0', '*remaining < 0'),
    ('tgdb-any-side', 'thegamesdb.cpp', 'type == "boxart" && Text(Member(image, "side")) == "front"',
     'type == "boxart"'),
    ('tgdb-any-platform', 'thegamesdb.cpp', 'platform.get<long long>() != thegamesdb_switch_platform',
     'false'),
    ('tgdb-429-fails', 'thegamesdb.cpp', 'if (response.status == 429) {', 'if (false) {'),
    ('match-first', 'scraper.cpp', 'if (equal.size() == 1) {', 'if (!equal.empty()) {'),
    ('ambiguous-writes', 'scraper.cpp', 'if (!ambiguous.empty()) {', 'if (false) {'),
    ('pick-ignored', 'scraper.cpp', 'if (record.id == pick.id) {', 'if (record.id != pick.id) {'),
    ('stop-continues', 'scraper.cpp', 'if (outcome == Outcome::Stopped) {\n                break;',
     'if (outcome == Outcome::Stopped) {\n                continue;'),
    ('half-account', 'scraper.cpp', 'missing.emplace_back("VIBEDEN_SS_PASSWORD");', ''),
    ('ss-first-lost', 'scraper.cpp', 'if (field.empty() && !value.empty()) {', 'if (!value.empty()) {'),
    ('normalize-tm', 'text.cpp', '{"\\xE2\\x84\\xA2", "\\xC2\\xAE", "\\xC2\\xA9"}',
     '{"\\xFF\\xFF", "\\xC2\\xAE", "\\xC2\\xA9"}'),
    ('redact-raw-only', 'text.cpp', 'encoded != secret', 'false'),
    ('trim-limit', 'metadata_writer.cpp', 'if (candidate.size() <= max_metadata_bytes) {',
     'if (candidate.size() <= max_metadata_bytes * 2) {'),
    ('temp-kept', 'metadata_writer.cpp',
     '        std::filesystem::remove(temporary, ec);\n        return fmt::format("could not replace',
     '        return fmt::format("could not replace'),
    ('stale-extension', 'metadata_writer.cpp', 'std::filesystem::remove(other, ec);', '(void)other;'),
    ('no-shrink', 'image.cpp', 'if (width <= max_image_side && height <= max_image_side) {',
     'if (true) {'),
    ('png-unbounded', 'image.cpp', 'if (width > side || height > side) {', 'if (false) {'),
]


def run(cmd, log):
    with log.open('w') as handle:
        return subprocess.run(cmd, stdout=handle, stderr=subprocess.STDOUT).returncode


def build(name, replace=None):
    folder = OUT / name
    shutil.rmtree(folder, ignore_errors=True)
    tree = folder / 'src'
    (tree / 'frontend_common').mkdir(parents=True)
    (tree / 'common').symlink_to(ROOT / 'src/common')
    shutil.copytree(SCRAPER, tree / 'frontend_common/metadata_scraper')
    if replace:
        file, old, new = replace
        path = tree / 'frontend_common/metadata_scraper' / file
        text = path.read_text()
        if text.count(old) != 1:
            raise RuntimeError(f'{name}: the text to mutate is not there exactly once')
        path.write_text(text.replace(old, new))
    binary = folder / 'scraper'
    code = run([CXX, '-std=c++20', '-O0', '-DFMT_HEADER_ONLY', '-w',
                f'-DMETADATA_SCRAPER_FIXTURES="{ROOT}/tools/metadata-scraper-harness/fixtures"',
                '-I', str(tree), '-I', str(ROOT / 'externals/stb'), '-I', JSON]
               + [str(tree / 'frontend_common/metadata_scraper' / s) for s in SOURCES]
               + [str(ROOT / 'tools/metadata-scraper-harness/cases.cpp'), str(OUT / 'stb.o'),
                  '-lCatch2Main', '-lCatch2', '-o', str(binary)], folder / 'build.log')
    if code != 0:
        raise RuntimeError(f'{name}: build failed, see {folder / "build.log"}')
    return binary


def failed_cases(name, binary):
    run([str(binary), '[metadata-scraper]'], OUT / name / 'run.log')
    text = (OUT / name / 'run.log').read_text(errors='replace')
    if 'All tests passed' in text:
        return 0
    for line in reversed(text.splitlines()):
        found = re.search(r'(\d+) failed', line)
        if line.startswith('test cases:') and found:
            return int(found.group(1))
    raise RuntimeError(f'{name}: no Catch2 totals, see {OUT / name / "run.log"}')


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    if run([CXX, '-std=c++20', '-O1', '-DFMT_HEADER_ONLY', '-w', '-c', '-I', str(ROOT / 'src'),
            '-I', str(ROOT / 'externals/stb'), str(ROOT / 'src/common/stb.cpp'), '-o',
            str(OUT / 'stb.o')], OUT / 'stb.log') != 0:
        raise RuntimeError('stb.cpp did not build')
    wanted = set(sys.argv[1:])
    unknown = wanted - {m[0] for m in MUTATIONS}
    if unknown:
        raise RuntimeError(f'unknown mutants: {sorted(unknown)}')
    if failed_cases('control', build('control')) != 0:
        raise RuntimeError('the unmutated control fails')
    print('control: 0 cases failed', flush=True)
    survivors = []
    for name, file, old, new in MUTATIONS:
        if wanted and name not in wanted:
            continue
        failed = failed_cases(name, build(name, (file, old, new)))
        print(f'{name}: {failed} cases failed', flush=True)
        if failed == 0:
            survivors.append(name)
    if survivors:
        print(f'survivors: {", ".join(survivors)}')
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
