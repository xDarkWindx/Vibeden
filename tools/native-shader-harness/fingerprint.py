#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""The translation fingerprint of the dump archive (docs/architecture-plan.md 12.6, R1).

fingerprint.sh runs the hidden case [.native-shader-captured] over the extracted archive and calls this script with the
run directory. Per program of the archive (every <stem>.ash; the case reads compute, task, mesh, fragment, vertex and
geometry ones) it digests the emitted SPIR-V module (<stem>.spv) and the line of the info report
(EDEN_NATIVE_INFO_REPORT: the translation-time counts of Shader::Info); a part the run did not produce is "-" (a program
that failed, or that the case does not read). The IR is not digested: the IR dumps of the whole archive take more than
1 GB of disk, and the module is the output a stale cache would keep. The fingerprint file holds the translation revision (src/shader_recompiler/translation_revision.h), the
Vulkan cache version (its base in vk_pipeline_cache.cpp plus the revision), the sha256 of the archive's manifest and of
the host facts file, the case's totals, one overall digest and the sorted per-program lines.

  write <run dir> <fingerprint file>   write the fingerprint of a run
  check <run dir> <fingerprint file>   compare a run with a written fingerprint:
      0  same output; or the revision or the Vulkan cache version moved (the output may differ: regenerate and commit,
         said on stdout)
      1  the output changed while the revision, the Vulkan cache version, the archive and the facts are the same: the
         programs that changed are listed, with the parts (module, report) that differ. A malformed file also gives 1
      2  the archive or the facts file changed: nothing is compared program by program; regenerate the fingerprint
  check-modules <run dir> <fingerprint file>   the same comparison of the modules only: the report column and the
      overall digest are not compared (a change that adds fields to the info report line, and not to the modules,
      shows its modules identical before the file is regenerated, docs/architecture-plan.md 12.6 R4). Exit codes as
      check; the revision is not consulted (the modules must be the same whatever it says)

Dump contents are data: this script only hashes bytes.
"""
import argparse
import hashlib
import re
import sys
from pathlib import Path

FORMAT = '# vibeden translation fingerprint 1 (tools/native-shader-harness/fingerprint.sh; generated, do not edit)'
ROOT = Path(__file__).resolve().parents[2]
SHORT = 16  # hex digits of a part digest: 64 bits, enough to tell 2 000 programs apart from their own past


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read_constant(path: Path, name: str) -> int:
    found = re.findall(rf'\b{name}\s*=\s*(\d+)\s*;', path.read_text(encoding='utf-8'))
    if len(found) != 1:
        sys.exit(f'fingerprint: {path}: expected one "{name} = <n>;", found {len(found)}')
    return int(found[0])


def header_of_tree() -> dict:
    revision = read_constant(ROOT / 'src/shader_recompiler/translation_revision.h', 'TRANSLATION_REVISION')
    base = read_constant(ROOT / 'src/video_core/renderer_vulkan/vk_pipeline_cache.cpp', 'CACHE_VERSION_BASE')
    return {'translation_revision': str(revision), 'vulkan_cache_version': str(base + revision)}


def measure(run: Path) -> tuple[dict, dict]:
    """The header fields and the per-program parts of one run directory (what fingerprint.sh left there)."""
    dump = run / 'dump'
    stems = sorted(path.stem for path in dump.glob('*.ash'))
    if not stems:
        sys.exit(f'fingerprint: no .ash program in {dump}')
    report = {}
    report_path = run / 'report.txt'
    for line in report_path.read_text(encoding='utf-8').splitlines() if report_path.exists() else []:
        name = line.split(' ', 1)[0]
        stem = name.rsplit('.', 1)[0]
        if stem in report:
            sys.exit(f'fingerprint: {stem} has two lines in the info report')
        report[stem] = sha256(line.encode())[:SHORT]
    programs = {}
    counts = {'modules': 0, 'report': 0}
    for stem in stems:
        parts = []
        path = run / 'spv' / f'{stem}.spv'
        if path.exists():
            parts.append(sha256(path.read_bytes())[:SHORT])
            counts['modules'] += 1
        else:
            parts.append('-')
        parts.append(report.get(stem, '-'))
        counts['report'] += stem in report
        programs[stem] = ' '.join(parts)
    stray = sorted(set(report) - set(stems))
    if stray:
        sys.exit(f'fingerprint: report lines for programs without an .ash: {", ".join(stray[:5])}')
    totals = (run / 'totals.txt').read_text(encoding='utf-8').strip()
    if 'test cases' not in totals:
        sys.exit(f'fingerprint: the case did not finish (totals: {totals!r})')
    manifest = ROOT / 'docs/dumps/shaders.manifest.tsv'
    facts = Path((run / 'facts.txt').read_text(encoding='utf-8').strip())
    header = header_of_tree()
    header['archive_manifest_sha256'] = sha256(manifest.read_bytes())
    header['host_facts'] = f'{facts.resolve().relative_to(ROOT)} {sha256(facts.read_bytes())}'
    header['catch_totals'] = totals
    header['programs'] = f'{len(stems)} (modules {counts["modules"]}, report lines {counts["report"]})'
    body = ''.join(f'{stem} {parts}\n' for stem, parts in programs.items())
    header['digest'] = sha256((totals + '\n' + body).encode())
    return header, programs


KEYS = ('translation_revision', 'vulkan_cache_version', 'archive_manifest_sha256', 'host_facts', 'catch_totals',
        'programs', 'digest')


def render(header: dict, programs: dict) -> str:
    lines = [FORMAT] + [f'{key} {header[key]}' for key in KEYS] + ['# program module report']
    lines += [f'{stem} {parts}' for stem, parts in programs.items()]
    return '\n'.join(lines) + '\n'


def parse(path: Path) -> tuple[dict, dict]:
    lines = path.read_text(encoding='utf-8').splitlines()
    if not lines or lines[0] != FORMAT:
        raise ValueError('not a fingerprint file of format 1')
    header = {}
    for key, line in zip(KEYS, lines[1:1 + len(KEYS)]):
        if not line.startswith(key + ' '):
            raise ValueError(f'expected "{key}", found {line!r}')
        header[key] = line[len(key) + 1:]
    if len(lines) < len(KEYS) + 2 or lines[len(KEYS) + 1] != '# program module report':
        raise ValueError('the program table header is missing')
    programs = {}
    for line in lines[len(KEYS) + 2:]:
        fields = line.split(' ')
        if len(fields) != 3 or fields[0] in programs:
            raise ValueError(f'malformed or repeated program line {line!r}')
        programs[fields[0]] = ' '.join(fields[1:])
    if list(programs) != sorted(programs):
        raise ValueError('program lines are not sorted')
    return header, programs


def differences(old: dict, new: dict, modules_only: bool = False) -> list[str]:
    out = []
    for stem in sorted(set(old) | set(new)):
        if stem not in old or stem not in new:
            out.append(f'{stem}: {"added" if stem in new else "removed"}')
            continue
        kinds = ('module',) if modules_only else ('module', 'report')
        changed = [kind for kind, a, b in zip(kinds, old[stem].split(), new[stem].split()) if a != b]
        if changed:
            out.append(f'{stem}: {", ".join(changed)} ({old[stem]} -> {new[stem]})')
    return out


def check_modules(header: dict, programs: dict, old_header: dict, old_programs: dict) -> int:
    """check-modules: the module column only (see the docstring)."""
    for key in ('archive_manifest_sha256', 'host_facts'):
        if old_header[key] != header[key]:
            print(f'fingerprint check-modules: STALE: {key} changed ({old_header[key]} -> {header[key]}); nothing '
                  'compared')
            return 2
    changed = differences(old_programs, programs, modules_only=True)
    if old_header['catch_totals'] != header['catch_totals']:
        changed.append(f'case totals: {old_header["catch_totals"]} -> {header["catch_totals"]}')
    modules = sum(1 for parts in programs.values() if parts.split()[0] != '-')
    if not changed:
        print(f'fingerprint check-modules: OK, {modules} modules identical over {len(programs)} programs (report '
              'lines not compared)')
        return 0
    print(f'fingerprint check-modules: FAILED: {len(changed)} change(s):')
    for line in changed:
        print('  ' + line)
    return 1


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('mode', choices=('write', 'check', 'check-modules'))
    parser.add_argument('run', type=Path)
    parser.add_argument('file', type=Path)
    args = parser.parse_args()
    header, programs = measure(args.run)
    if args.mode == 'write':
        args.file.write_text(render(header, programs), encoding='utf-8')
        print(f'fingerprint written: {args.file} (revision {header["translation_revision"]}, Vulkan cache '
              f'{header["vulkan_cache_version"]}, {header["programs"]}, digest {header["digest"][:16]})')
        return 0
    try:
        old_header, old_programs = parse(args.file)
    except (OSError, ValueError) as error:
        print(f'fingerprint check: FAILED: {args.file}: {error}')
        return 1
    if args.mode == 'check-modules':
        return check_modules(header, programs, old_header, old_programs)
    print(f'fingerprint check: {header["programs"]}; case totals: {header["catch_totals"]}')
    for key in ('archive_manifest_sha256', 'host_facts'):
        if old_header[key] != header[key]:
            print(f'fingerprint check: STALE: {key} changed ({old_header[key]} -> {header[key]}): the archive or the '
                  'facts are not the ones fingerprinted; nothing compared. Regenerate with fingerprint.sh write and '
                  'commit the file')
            return 2
    changed = differences(old_programs, programs)
    if old_header['catch_totals'] != header['catch_totals']:
        changed.append(f'case totals: {old_header["catch_totals"]} -> {header["catch_totals"]}')
    moved = [key for key in ('translation_revision', 'vulkan_cache_version') if old_header[key] != header[key]]
    if moved:
        what = ', '.join(f'{key} {old_header[key]} -> {header[key]}' for key in moved)
        if old_header['translation_revision'] == header['translation_revision']:
            what += ' (only the Vulkan base moved: right only for a change the OpenGL translation does not see)'
        print(f'fingerprint check: {what}; {len(changed)} program(s) with another output'
              + (': regenerate with fingerprint.sh write and commit the file' if changed else
                 ' (a bump without an output change in the archive)'))
        for line in changed:
            print('  ' + line)
        return 0
    if old_header['digest'] == header['digest'] and not changed:
        print(f'fingerprint check: OK, digest {header["digest"][:16]} (revision {header["translation_revision"]}, '
              f'Vulkan cache {header["vulkan_cache_version"]})')
        return 0
    print(f'fingerprint check: FAILED: the translation output changed with revision {header["translation_revision"]} '
          f'and Vulkan cache version {header["vulkan_cache_version"]} unchanged: bump TRANSLATION_REVISION '
          f'(src/shader_recompiler/translation_revision.h), or a backend base for a change only it sees, and '
          f'regenerate. {len(changed)} change(s):')
    for line in changed:
        print('  ' + line)
    return 1


if __name__ == '__main__':
    sys.exit(main())
