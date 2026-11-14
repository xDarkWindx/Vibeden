#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""The translation fingerprint of the dump archive (docs/architecture-plan.md 12.6, R1).

fingerprint.sh runs the hidden case [.native-shader-captured] over the extracted archive and calls this script with the
run directory. Per program of the archive (every <stem>.ash; the case reads compute, task, mesh, fragment, vertex and
geometry ones) it digests the emitted SPIR-V module (<stem>.spv) and the line of the info report
(EDEN_NATIVE_INFO_REPORT: the translation-time counts of Shader::Info); a part the run did not produce is "-" (a program
that failed, or that the case does not read). The IR is not digested: the IR dumps of the whole archive take more than
1 GB of disk, and the module is the output a stale cache would keep. The same case lowers every native program of the
archive (<title>_native_<base>_*.bin, the programs as the game gave them) with this tree's lowering and writes one
digest per program (EDEN_NATIVE_LOWERED_REPORT, lowered.txt; docs/speed-round.md V7.2 item 2): the .ash files are the
code after the lowering of the build that dumped them, so only these programs see a change of the lowering, which is
what a cached record holds. The fingerprint file (format 2) holds the two revisions (src/shader_recompiler/
translation_revision.h: RECORD_REVISION, what a cached record means, and TRANSLATION_REVISION, what is computed from
it), the Vulkan cache version (its base in vk_pipeline_cache.cpp plus RECORD_REVISION), the sha256 of the archive's
manifest and of the host facts file, the case's totals, one overall digest of the modules and report lines (the same
formula as format 1, so the digest of a translation that did not change stays the same), the lowering's counts and
digest, the sorted per-program lines and the sorted per-native-program lowering lines.

  write <run dir> <fingerprint file>   write the fingerprint of a run
  check <run dir> <fingerprint file>   compare a run with a written fingerprint:
      0  same output; or each part that changed has its revision moved (the output may differ: regenerate and commit,
         said on stdout)
      1  with the archive and the facts the same: the lowering of a native program changed while RECORD_REVISION did
         not (the records of the caches would keep the old lowering), or a module or a report line changed while
         TRANSLATION_REVISION and the Vulkan base did not; the programs are listed, with the parts (module, report,
         lowered) that differ. A malformed file, or one of format 1, also gives 1
      2  the archive or the facts file changed: nothing is compared program by program; regenerate the fingerprint
  check-modules <run dir> <fingerprint file>   the same comparison of the modules and the lowering only: the report
      column and the overall digest are not compared (a change that adds fields to the info report line, and not to
      the modules, shows its modules identical before the file is regenerated, docs/architecture-plan.md 12.6 R4). Exit
      codes as check; the revisions are not consulted (the modules and the lowering must be the same whatever they say)
  every mode: 3 (INVALID) for a run that is not valid, before anything is written or compared (below)

A run is valid before anything is compared or written (R1-B1, docs/architecture-plan.md 12.6.13); otherwise every mode
refuses it with exit 3 and the reason (INVALID), whatever the revision says:
  - status.txt (the case's exit status, written by fingerprint.sh) is a number below 128 and not 124 (timeout); 128 and
    above is a signal (139: SIGSEGV through the shell);
  - case.log has exactly one Catch2 totals block in Catch2's exact form ("test cases: N | ..." then "assertions: ...", or
    "All tests passed (...)"), with N the number of test cases the wrapper expects for its filter (--cases); "No test
    cases matched" or "No tests ran" is an empty selection;
  - the status is what Catch2 returns for those totals: the number of failed assertions, at most 255 (Catch2 3.4,
    Session::run; checked in 12.6.14: one case with two failed assertions returns 2);
  - case.log has no fatal-error banner ("due to a fatal error condition", a "SIG... - " signal line) nor
    "terminate called";
  - the report has one closing line per dump loop of the case (FAMILIES: written at the normal end of the loop), whose
    counts agree with the .ash files of its suffixes, its program lines, the modules on disk, and whose refusals account
    for the failed test cases (each failed test case is a loop that refused programs, as the 14 known compute
    refusals of docs/gpu-contract-inventory.md 7.9.47 are: that failure is accepted, it is part of the fingerprint);
  - lowered.txt has one line per native program of the archive, sorted, and its closing line (written at the normal end
    of the lowering loop) whose counts agree with them.
The closing lines are not part of the per-program digests nor of the overall digest, so fingerprints written before
them stay comparable.

Dump contents are data: this script only hashes bytes.
"""
import argparse
import hashlib
import re
import sys
from pathlib import Path

FORMAT = '# vibeden translation fingerprint 2 (tools/native-shader-harness/fingerprint.sh; generated, do not edit)'
PROGRAM_TABLE = '# program module report'
LOWERED_TABLE = '# native program lowered'
ROOT = Path(__file__).resolve().parents[2]
SHORT = 16  # hex digits of a part digest: 64 bits, enough to tell 2 000 programs apart from their own past
INVALID = 3  # exit status of a run that is not valid (R1-B1)
# The dump loops of the hidden case, by the suffixes their closing line names (native_shader_captured.cpp,
# WriteClosingLine): compute; task and mesh; fragment, geometry and vertex. Other .ash files (uk) are read by none.
FAMILIES = ('cs', 'ms,ts', 'fs,gs,vs')
CLOSING = re.compile(r'#closing (\S+) read=(\d+) skipped=(\d+) translated=(\d+) emitted=(\d+) refused=(\d+)')
# The lowering loop of the case (native_shader_captured.cpp, WriteLoweredReport): a line per native program, then this.
LOWERED_CLOSING = re.compile(r'#closing lowered read=(\d+) accepted=(\d+) refused=(\d+) exceptions=(\d+)')
LOWERED_LINE = re.compile(r'(\S+_native_\S+\.bin) ([0-9a-f]{16}|exception)')
# Catch2's totals (catch_reporter_helpers.cpp, printTestRunTotals): a count, then " | <n> <column>" for each nonzero
# column, or "- none -" for a zero count; or the all-passed line. The numbers of the two rows are right-aligned to the
# wider of the two, so a count has as many spaces before it as the other row has more digits.
COLUMNS = r'(?: \| +\d+ (?:passed|failed|skipped|failed as expected))*'
TEST_CASES = re.compile(rf'test cases: +(?:(\d+)({COLUMNS})|- none -)')
ASSERTIONS = re.compile(rf'assertions: +(?:(\d+)({COLUMNS})|- none -)')
ALL_PASSED = re.compile(r'All tests passed \((\d+) assertions? in (\d+) test cases?\)')
FATAL = (re.compile(r'due to a fatal error condition'), re.compile(r'^\s*SIG[A-Z]+ - ', re.M),
         re.compile(r'terminate called'))


class Invalid(Exception):
    """A run that cannot be fingerprinted (R1-B1)."""


def column(columns: str, name: str) -> int:
    found = re.search(rf' \| +(\d+) {name}(?: \||$)', columns)
    return int(found.group(1)) if found else 0


def case_totals(log: str, cases: int, status: int) -> str:
    """The case's totals as the fingerprint keeps them, once the log and the status say the run is valid."""
    for pattern in FATAL:
        found = pattern.search(log)
        if found:
            raise Invalid(f'the case log has a fatal error ({found.group(0).strip()!r}): the case did not end normally')
    if 'No test cases matched' in log or re.search(r'^No tests ran$', log, re.M):
        raise Invalid('no test case was selected (the filter matched nothing)')
    lines = log.splitlines()
    starts = [index for index, line in enumerate(lines)
              if line.startswith('test cases:') or line.startswith('All tests passed')]
    if not starts:
        raise Invalid('the case log has no Catch2 totals: the case did not finish')
    if len(starts) != 1 or sum(line.startswith('assertions:') for line in lines) > 1:
        raise Invalid('the case log has more than one Catch2 totals block')
    first = lines[starts[0]]
    passed = ALL_PASSED.fullmatch(first)
    if passed:
        if any(line.startswith('assertions:') for line in lines):
            raise Invalid('the case log has an assertions line beside "All tests passed"')
        total, failed_cases, failed_assertions, totals = int(passed.group(2)), 0, 0, first
    else:
        second = lines[starts[0] + 1] if starts[0] + 1 < len(lines) else ''
        test_cases, assertions = TEST_CASES.fullmatch(first), ASSERTIONS.fullmatch(second)
        if not test_cases or not assertions:
            raise Invalid(f'the Catch2 totals are not in Catch2\'s form: {first!r}, {second!r}')
        total = int(test_cases.group(1) or 0)
        failed_cases = column(test_cases.group(2) or '', 'failed')
        failed_assertions = column(assertions.group(2) or '', 'failed')
        totals = f'{first}; {second}'
    if total != cases:
        raise Invalid(f'the case ran {total} test case(s); the wrapper expects {cases} for its filter')
    if status != min(failed_assertions, 255):
        raise Invalid(f'the case exited with {status} but its totals say {failed_assertions} failed assertion(s) '
                      f'({failed_cases} failed test case(s)): the status and the log are not of the same run')
    return totals


def run_status(run: Path) -> int:
    try:
        text = (run / 'status.txt').read_text(encoding='utf-8').strip()
    except OSError:
        raise Invalid('no status.txt: the exit status of the case did not reach the measurer') from None
    if not re.fullmatch(r'\d+', text):
        raise Invalid(f'status.txt is not an exit status: {text!r}')
    status = int(text)
    if status == 124 or status >= 128:
        raise Invalid(f'the case exited with {status}: killed by a signal or a timeout (124, 137, 128 and above)')
    return status


def closing_counts(closing: dict, stems: list, report: dict, modules: set, failed_cases: int) -> None:
    """The closing lines against the archive, the report's program lines and the modules on disk."""
    if sorted(closing) != sorted(FAMILIES):
        missing = sorted(set(FAMILIES) - set(closing))
        raise Invalid(f'the report has no closing line for {", ".join(missing) or "-"} (closing lines: '
                      f'{", ".join(sorted(closing)) or "none"}): a dump loop did not reach its normal end')
    refusing = 0
    for family in FAMILIES:
        read, skipped, translated, emitted, refused = closing[family]
        suffixes = family.split(',')
        mine = [stem for stem in stems if stem.rsplit('_', 1)[-1] in suffixes]
        lines = sum(1 for stem in report if stem.rsplit('_', 1)[-1] in suffixes)
        kept = sum(1 for stem in modules if stem.rsplit('_', 1)[-1] in suffixes)
        problems = []
        if read != len(mine):
            problems.append(f'read {read}, the archive has {len(mine)}')
        if translated != lines:
            problems.append(f'translated {translated}, the report has {lines} program line(s)')
        if emitted != kept:
            problems.append(f'emitted {emitted}, {kept} module(s) on disk')
        if skipped + translated > read or emitted > translated or refused > read:
            problems.append('the counts contradict each other')
        if problems:
            raise Invalid(f'the closing line of {family} does not agree with the run: {"; ".join(problems)}')
        refusing += refused != 0
    stray = sorted(stem for stem in modules if stem.rsplit('_', 1)[-1] not in ','.join(FAMILIES).split(','))
    if stray:
        raise Invalid(f'modules of programs no dump loop reads: {", ".join(stray[:5])}')
    if failed_cases != refusing:
        raise Invalid(f'{failed_cases} failed test case(s), {refusing} dump loop(s) with refusals: a test case failed '
                      'for another reason than its refused programs')


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read_constant(path: Path, name: str) -> int:
    found = re.findall(rf'\b{name}\s*=\s*(\d+)\s*;', path.read_text(encoding='utf-8'))
    if len(found) != 1:
        sys.exit(f'fingerprint: {path}: expected one "{name} = <n>;", found {len(found)}')
    return int(found[0])


def header_of_tree() -> dict:
    header = ROOT / 'src/shader_recompiler/translation_revision.h'
    record = read_constant(header, 'RECORD_REVISION')
    translation = read_constant(header, 'TRANSLATION_REVISION')
    base = read_constant(ROOT / 'src/video_core/renderer_vulkan/vk_pipeline_cache.cpp', 'CACHE_VERSION_BASE')
    return {'record_revision': str(record), 'translation_revision': str(translation),
            'vulkan_cache_version': str(base + record)}


def lowered_lines(run: Path, dump: Path) -> tuple[dict, str]:
    """The lowering digests of the native programs (lowered.txt) and their counts, once they agree with the archive."""
    natives = sorted(path.name for path in dump.glob('*.bin') if '_native_' in path.name)
    try:
        lines = (run / 'lowered.txt').read_text(encoding='utf-8').splitlines()
    except OSError:
        raise Invalid('no lowered.txt: the lowering loop of the case did not run (EDEN_NATIVE_LOWERED_REPORT)') from None
    if not lines or not lines[-1].startswith('#closing'):
        raise Invalid('lowered.txt has no closing line at its end: the lowering loop did not reach its normal end')
    closing = LOWERED_CLOSING.fullmatch(lines[-1])
    if not closing:
        raise Invalid(f'malformed closing line in lowered.txt: {lines[-1]!r}')
    read, accepted, refused, exceptions = (int(value) for value in closing.groups())
    lowered = {}
    for line in lines[:-1]:
        found = LOWERED_LINE.fullmatch(line)
        if not found or found.group(1) in lowered:
            raise Invalid(f'malformed or repeated line in lowered.txt: {line!r}')
        lowered[found.group(1)] = found.group(2)
    problems = []
    if list(lowered) != natives:
        problems.append(f'{len(lowered)} line(s) for {len(natives)} native program(s) of the archive, or not the same '
                        'names in order')
    if read != len(natives):
        problems.append(f'read {read}, the archive has {len(natives)}')
    if accepted + refused + exceptions != read:
        problems.append('accepted, refused and exceptions do not add up to read')
    if exceptions != sum(value == 'exception' for value in lowered.values()):
        problems.append(f'exceptions {exceptions}, the lines say otherwise')
    if problems:
        raise Invalid(f'the lowering report does not agree with the run: {"; ".join(problems)}')
    return lowered, f'{read} (accepted {accepted}, refused {refused}, exceptions {exceptions})'


def measure(run: Path, cases: int) -> tuple[dict, dict, dict]:
    """The header fields and the per-program parts of one run directory (what fingerprint.sh left there). Raises
    Invalid, before anything is compared, for a run that is not valid (the module docstring)."""
    status = run_status(run)
    try:
        log = (run / 'case.log').read_text(encoding='utf-8', errors='replace')
    except OSError:
        raise Invalid('no case.log') from None
    totals = case_totals(log, cases, status)
    dump = run / 'dump'
    stems = sorted(path.stem for path in dump.glob('*.ash'))
    if not stems:
        raise Invalid(f'no .ash program in {dump}')
    report = {}
    closing = {}
    report_path = run / 'report.txt'
    for line in report_path.read_text(encoding='utf-8').splitlines() if report_path.exists() else []:
        if line.startswith('#'):
            found = CLOSING.fullmatch(line)
            if not found or found.group(1) in closing:
                raise Invalid(f'malformed or repeated closing line in the info report: {line!r}')
            closing[found.group(1)] = tuple(int(value) for value in found.groups()[1:])
            continue
        name = line.split(' ', 1)[0]
        stem = name.rsplit('.', 1)[0]
        if stem in report:
            raise Invalid(f'{stem} has two lines in the info report')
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
        raise Invalid(f'report lines for programs without an .ash: {", ".join(stray[:5])}')
    spv = run / 'spv'
    modules = {path.stem for path in spv.glob('*.spv')} if spv.is_dir() else set()
    if modules - set(stems):
        raise Invalid(f'modules without an .ash: {", ".join(sorted(modules - set(stems))[:5])}')
    failed_cases = 0 if totals.startswith('All tests passed') else column(totals.split(';')[0], 'failed')
    closing_counts(closing, stems, report, modules, failed_cases)
    lowered, lowered_counts = lowered_lines(run, dump)
    manifest = ROOT / 'docs/dumps/shaders.manifest.tsv'
    facts = Path((run / 'facts.txt').read_text(encoding='utf-8').strip())
    header = header_of_tree()
    header['archive_manifest_sha256'] = sha256(manifest.read_bytes())
    header['host_facts'] = f'{facts.resolve().relative_to(ROOT)} {sha256(facts.read_bytes())}'
    header['catch_totals'] = totals
    header['programs'] = f'{len(stems)} (modules {counts["modules"]}, report lines {counts["report"]})'
    body = ''.join(f'{stem} {parts}\n' for stem, parts in programs.items())
    header['digest'] = sha256((totals + '\n' + body).encode())
    header['lowered'] = lowered_counts
    header['lowered_digest'] = sha256(''.join(f'{name} {value}\n' for name, value in lowered.items()).encode())
    return header, programs, lowered


KEYS = ('record_revision', 'translation_revision', 'vulkan_cache_version', 'archive_manifest_sha256', 'host_facts',
        'catch_totals', 'programs', 'digest', 'lowered', 'lowered_digest')


def render(header: dict, programs: dict, lowered: dict) -> str:
    lines = [FORMAT] + [f'{key} {header[key]}' for key in KEYS] + [PROGRAM_TABLE]
    lines += [f'{stem} {parts}' for stem, parts in programs.items()]
    lines += [LOWERED_TABLE] + [f'{name} {value}' for name, value in lowered.items()]
    return '\n'.join(lines) + '\n'


def parse(path: Path) -> tuple[dict, dict, dict]:
    lines = path.read_text(encoding='utf-8').splitlines()
    if not lines or lines[0] != FORMAT:
        raise ValueError('not a fingerprint file of format 2 (a file of format 1 has no lowering table: regenerate it '
                         'with fingerprint.sh write)')
    header = {}
    for key, line in zip(KEYS, lines[1:1 + len(KEYS)]):
        if not line.startswith(key + ' '):
            raise ValueError(f'expected "{key}", found {line!r}')
        header[key] = line[len(key) + 1:]
    if len(header) != len(KEYS) or len(lines) < len(KEYS) + 2 or lines[len(KEYS) + 1] != PROGRAM_TABLE:
        raise ValueError('the program table header is missing')
    rest = lines[len(KEYS) + 2:]
    if LOWERED_TABLE not in rest:
        raise ValueError('the lowering table header is missing')
    split = rest.index(LOWERED_TABLE)
    programs = {}
    for line in rest[:split]:
        fields = line.split(' ')
        if len(fields) != 3 or fields[0] in programs:
            raise ValueError(f'malformed or repeated program line {line!r}')
        programs[fields[0]] = ' '.join(fields[1:])
    if list(programs) != sorted(programs):
        raise ValueError('program lines are not sorted')
    lowered = {}
    for line in rest[split + 1:]:
        found = LOWERED_LINE.fullmatch(line)
        if not found or found.group(1) in lowered:
            raise ValueError(f'malformed or repeated lowering line {line!r}')
        lowered[found.group(1)] = found.group(2)
    if list(lowered) != sorted(lowered):
        raise ValueError('lowering lines are not sorted')
    return header, programs, lowered


def lowering_differences(old: dict, new: dict) -> list[str]:
    out = []
    for name in sorted(set(old) | set(new)):
        if name not in old or name not in new:
            out.append(f'{name}: lowered, {"added" if name in new else "removed"}')
        elif old[name] != new[name]:
            out.append(f'{name}: lowered ({old[name]} -> {new[name]})')
    return out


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


def check_modules(header: dict, programs: dict, old_header: dict, old_programs: dict, lowered: dict | None = None,
                  old_lowered: dict | None = None) -> int:
    """check-modules: the module column and the lowering only (see the docstring)."""
    for key in ('archive_manifest_sha256', 'host_facts'):
        if old_header[key] != header[key]:
            print(f'fingerprint check-modules: STALE: {key} changed ({old_header[key]} -> {header[key]}); nothing '
                  'compared')
            return 2
    changed = differences(old_programs, programs, modules_only=True)
    changed += lowering_differences(old_lowered or {}, lowered or {})
    if old_header['catch_totals'] != header['catch_totals']:
        changed.append(f'case totals: {old_header["catch_totals"]} -> {header["catch_totals"]}')
    modules = sum(1 for parts in programs.values() if parts.split()[0] != '-')
    if not changed:
        print(f'fingerprint check-modules: OK, {modules} modules identical over {len(programs)} programs, lowering of '
              f'{len(lowered or {})} native programs identical (report lines not compared)')
        return 0
    print(f'fingerprint check-modules: FAILED: {len(changed)} change(s):')
    for line in changed:
        print('  ' + line)
    return 1


def check(header: dict, programs: dict, lowered: dict, old_header: dict, old_programs: dict,
          old_lowered: dict) -> int:
    """check: the two revisions each guard their part (the module docstring)."""
    print(f'fingerprint check: {header["programs"]}; lowered {header["lowered"]}; case totals: '
          f'{header["catch_totals"]}')
    for key in ('archive_manifest_sha256', 'host_facts'):
        if old_header[key] != header[key]:
            print(f'fingerprint check: STALE: {key} changed ({old_header[key]} -> {header[key]}): the archive or the '
                  'facts are not the ones fingerprinted; nothing compared. Regenerate with fingerprint.sh write and '
                  'commit the file')
            return 2
    translation = differences(old_programs, programs)
    if old_header['catch_totals'] != header['catch_totals']:
        translation.append(f'case totals: {old_header["catch_totals"]} -> {header["catch_totals"]}')
    lowering = lowering_differences(old_lowered, lowered)
    record_moved = old_header['record_revision'] != header['record_revision']
    translation_moved = old_header['translation_revision'] != header['translation_revision']
    # The Vulkan cache version is its base plus RECORD_REVISION: it moving without RECORD_REVISION is the base.
    base_moved = old_header['vulkan_cache_version'] != header['vulkan_cache_version'] and not record_moved
    moved = [key for key in ('record_revision', 'translation_revision', 'vulkan_cache_version')
             if old_header[key] != header[key]]
    failed = False
    if lowering and not record_moved:
        failed = True
        print(f'fingerprint check: FAILED: the lowering of {len(lowering)} native program(s) changed with '
              f'RECORD_REVISION {header["record_revision"]} unchanged: the cached records hold the lowered code, so '
              'bump RECORD_REVISION (src/shader_recompiler/translation_revision.h; it drops the caches) and '
              'regenerate:')
        for line in lowering:
            print('  ' + line)
    if translation and not translation_moved and not base_moved:
        failed = True
        print(f'fingerprint check: FAILED: the translation output changed with TRANSLATION_REVISION '
              f'{header["translation_revision"]} and the Vulkan base unchanged: bump TRANSLATION_REVISION '
              '(src/shader_recompiler/translation_revision.h), or a backend base for a change only it sees, and '
              f'regenerate. {len(translation)} change(s):')
        for line in translation:
            print('  ' + line)
    if failed:
        return 1
    if moved:
        what = ', '.join(f'{key} {old_header[key]} -> {header[key]}' for key in moved)
        if base_moved and not translation_moved:
            what += ' (only the Vulkan base moved: right only for a change the OpenGL translation does not see)'
        changed = lowering + translation
        print(f'fingerprint check: {what}; {len(changed)} change(s)'
              + (': regenerate with fingerprint.sh write and commit the file' if changed else
                 ' (a bump without an output change in the archive)'))
        for line in changed:
            print('  ' + line)
        return 0
    if (old_header['digest'] == header['digest'] and old_header['lowered_digest'] == header['lowered_digest']
            and not translation and not lowering):
        print(f'fingerprint check: OK, digest {header["digest"][:16]}, lowering {header["lowered_digest"][:16]} '
              f'(record revision {header["record_revision"]}, translation revision {header["translation_revision"]}, '
              f'Vulkan cache {header["vulkan_cache_version"]})')
        return 0
    print('fingerprint check: FAILED: a digest differs with no program named (a malformed file?): regenerate')
    return 1


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('mode', choices=('write', 'check', 'check-modules'))
    parser.add_argument('run', type=Path)
    parser.add_argument('file', type=Path)
    parser.add_argument('--cases', type=int, required=True,
                        help='the number of test cases the wrapper\'s filter selects (fingerprint.sh says it)')
    args = parser.parse_args()
    try:
        header, programs, lowered = measure(args.run, args.cases)
    except Invalid as error:
        print(f'fingerprint {args.mode}: INVALID run ({args.run}): {error}; nothing written or compared')
        return INVALID
    if args.mode == 'write':
        args.file.write_text(render(header, programs, lowered), encoding='utf-8')
        print(f'fingerprint written: {args.file} (record revision {header["record_revision"]}, translation revision '
              f'{header["translation_revision"]}, Vulkan cache {header["vulkan_cache_version"]}, {header["programs"]}, '
              f'digest {header["digest"][:16]}, lowered {header["lowered"]}, lowering digest '
              f'{header["lowered_digest"][:16]})')
        return 0
    try:
        old_header, old_programs, old_lowered = parse(args.file)
    except (OSError, ValueError) as error:
        print(f'fingerprint {args.mode}: FAILED: {args.file}: {error}')
        return 1
    if args.mode == 'check-modules':
        return check_modules(header, programs, old_header, old_programs, lowered, old_lowered)
    return check(header, programs, lowered, old_header, old_programs, old_lowered)


if __name__ == '__main__':
    sys.exit(main())
