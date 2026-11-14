#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Self-check of fingerprint.py (docs/architecture-plan.md 12.6, R1 and R4): check-modules compares the module column
only, and check still sees a report that changed (synthetic headers and program tables, no run); and the validity of a
run (R1-B1, 12.6.13): the real script, run as fingerprint.sh runs it, over synthetic run directories (a few .ash files,
modules, an info report with its closing lines, a Catch2 log and the status), refuses with exit 3 every run that is not
valid and accepts the known assertion failure.

Run: python3 -I tools/native-shader-harness/test_fingerprint.py
"""
import contextlib
import hashlib
import io
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fingerprint  # noqa: E402

HEADER = {'translation_revision': '7', 'vulkan_cache_version': '46', 'archive_manifest_sha256': 'aa',
          'host_facts': 'facts bb', 'catch_totals': 'test cases: 3', 'programs': '3', 'digest': 'cc'}
OLD = {'a_cs': '1111 2222', 'b_fs': '3333 4444', 'c_vs': '- -'}


def run(header, programs, old_header=HEADER, old_programs=OLD):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = fingerprint.check_modules(header, programs, old_header, old_programs)
    return code, out.getvalue()


class ModulesOnly(unittest.TestCase):
    def test_report_lines_that_changed_are_not_compared(self):
        new = {'a_cs': '1111 9999', 'b_fs': '3333 8888', 'c_vs': '- -'}
        code, text = run(dict(HEADER, digest='dd'), new)
        self.assertEqual(code, 0, text)
        self.assertIn('OK, 2 modules identical over 3 programs', text)
        # The full comparison sees them.
        self.assertEqual(len(fingerprint.differences(OLD, new)), 2)
        self.assertEqual(fingerprint.differences(OLD, new, modules_only=True), [])

    def test_a_module_that_changed_fails_naming_it(self):
        code, text = run(HEADER, {'a_cs': '1111 2222', 'b_fs': '5555 4444', 'c_vs': '- -'})
        self.assertEqual(code, 1, text)
        self.assertIn('b_fs: module (3333 4444 -> 5555 4444)', text)
        self.assertNotIn('a_cs', text)

    def test_a_module_that_appears_or_disappears_fails(self):
        code, text = run(HEADER, {'a_cs': '- 2222', 'b_fs': '3333 4444', 'c_vs': '6666 7777'})
        self.assertEqual(code, 1, text)
        self.assertIn('a_cs: module', text)
        self.assertIn('c_vs: module', text)

    def test_a_program_added_or_removed_fails(self):
        code, text = run(HEADER, {'a_cs': '1111 2222', 'b_fs': '3333 4444'})
        self.assertEqual(code, 1, text)
        self.assertIn('c_vs: removed', text)

    def test_other_case_totals_fail(self):
        code, text = run(dict(HEADER, catch_totals='test cases: 4'), dict(OLD))
        self.assertEqual(code, 1, text)
        self.assertIn('case totals', text)

    def test_another_archive_or_facts_is_stale(self):
        for key in ('archive_manifest_sha256', 'host_facts'):
            code, text = run(dict(HEADER, **{key: 'zz'}), dict(OLD))
            self.assertEqual(code, 2, text)
            self.assertIn('STALE', text)


SCRIPT = Path(__file__).resolve().parent / 'fingerprint.py'
FACTS = fingerprint.ROOT / 'docs/reference/host-rtx5060ti-610.88/host-facts.txt'
# Two compute programs (one refused), a mesh one, a fragment one and a vertex one without a .env (skipped), and one
# that no loop reads (uk).
TRANSLATED = ('t_0001_cs', 't_0003_ms', 't_0004_fs')
CLOSING = {'cs': 'read=2 skipped=0 translated=1 emitted=1 refused=1',
           'ms,ts': 'read=1 skipped=0 translated=1 emitted=1 refused=0',
           'fs,gs,vs': 'read=2 skipped=1 translated=1 emitted=1 refused=0'}
BANNER = 'Filters: [.native-shader-captured]\nRandomness seeded to: 1\n\nnative_ir is a Catch2 v3.4.0 host application.\n'
KNOWN_FAILURE = (BANNER + 'case.cpp:971: FAILED:\n  CHECK( failures.empty() )\n\n' + '=' * 79 + '\n'
                 'test cases: 3 | 2 passed | 1 failed\nassertions: 8 | 7 passed | 1 failed\n\n')


def make_run(directory: Path, log: str = KNOWN_FAILURE, status='1', closing=None) -> Path:
    run = directory / 'run'
    (run / 'dump').mkdir(parents=True)
    (run / 'spv').mkdir()
    for stem in ('t_0001_cs', 't_0002_cs', 't_0003_ms', 't_0004_fs', 't_0005_vs', 't_0006_uk'):
        (run / 'dump' / f'{stem}.ash').write_bytes(stem.encode())
    report = ''
    for stem in TRANSLATED:
        (run / 'spv' / f'{stem}.spv').write_bytes(b'module ' + stem.encode())
        report += f'{stem}.ash instructions=10 untracked_global=0\n'
    for family, counts in (CLOSING if closing is None else closing).items():
        report += f'#closing {family} {counts}\n'
    (run / 'report.txt').write_text(report, encoding='utf-8')
    (run / 'case.log').write_text(log, encoding='utf-8')
    if status is not None:
        (run / 'status.txt').write_text(status + '\n', encoding='utf-8')
    (run / 'facts.txt').write_text(f'{FACTS}\n', encoding='utf-8')
    return run


def measurer(mode: str, run: Path, file: Path, cases: int = 3):
    result = subprocess.run([sys.executable, '-I', str(SCRIPT), mode, str(run), str(file), '--cases', str(cases)],
                            capture_output=True, text=True, check=False)
    return result.returncode, result.stdout + result.stderr


class RunValidity(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.directory = Path(self.temp.name)
        self.file = self.directory / 'translation.fingerprint'

    def tearDown(self):
        self.temp.cleanup()

    def refused(self, reason: str, mode: str = 'write', cases: int = 3, **run):
        code, text = measurer(mode, make_run(self.directory, **run), self.file, cases)
        self.assertEqual(code, fingerprint.INVALID, text)
        self.assertIn('INVALID run', text)
        self.assertIn(reason, text)
        self.assertFalse(self.file.exists() and mode == 'write', 'an invalid run wrote a fingerprint')

    def test_the_known_assertion_failure_is_a_valid_run(self):
        run = make_run(self.directory)
        code, text = measurer('write', run, self.file)
        self.assertEqual(code, 0, text)
        written = self.file.read_text(encoding='utf-8')
        self.assertIn('catch_totals test cases: 3 | 2 passed | 1 failed; assertions: 8 | 7 passed | 1 failed', written)
        self.assertIn('programs 6 (modules 3, report lines 3)', written)
        # The closing lines are not in the per-program parts.
        self.assertNotIn('closing', written)
        line = 't_0001_cs.ash instructions=10 untracked_global=0'
        self.assertIn(hashlib.sha256(line.encode()).hexdigest()[:fingerprint.SHORT], written)
        for mode in ('check', 'check-modules'):
            code, text = measurer(mode, run, self.file)
            self.assertEqual(code, 0, text)
            self.assertIn('OK', text)

    def test_catch2_aligned_totals_are_its_form(self):
        # Catch2 right-aligns the numbers of the two rows: with ten assertions or more the test case counts are padded.
        log = KNOWN_FAILURE.replace('test cases: 3 | 2 passed | 1 failed\nassertions: 8 | 7 passed | 1 failed',
                                    'test cases:  3 |  2 passed | 1 failed\nassertions: 12 | 11 passed | 1 failed')
        code, text = measurer('write', make_run(self.directory, log=log), self.file)
        self.assertEqual(code, 0, text)
        self.assertIn('catch_totals test cases:  3 |  2 passed | 1 failed; assertions: 12 | 11 passed | 1 failed',
                      self.file.read_text(encoding='utf-8'))

    def test_a_fatal_signal_with_catch2_totals_is_refused(self):
        # The reviewer's case (history/reviewer-2026-11-14.md 2.3): Catch2 prints its totals after the signal; here
        # with a status that agrees with them, as a wrapper that lost the real status would leave it.
        log = (BANNER + 'case.cpp:957: FAILED:\ndue to a fatal error condition:\n  SIGSEGV - Segmentation violation '
               'signal\n\n' + '=' * 79 + '\ntest cases: 3 | 2 passed | 1 failed\nassertions: 8 | 7 passed | 1 failed\n')
        self.refused('fatal error', log=log)

    def test_terminate_called_is_refused(self):
        self.refused('fatal error', log='terminate called after throwing an instance of \'int\'\n' + KNOWN_FAILURE)

    def test_a_signal_status_with_normal_totals_is_refused(self):
        self.refused('killed by a signal or a timeout', status='139')

    def test_a_timeout_status_is_refused(self):
        self.refused('killed by a signal or a timeout', status='124')

    def test_no_status_is_refused(self):
        self.refused('no status.txt', status=None)

    def test_a_status_that_disagrees_with_the_totals_is_refused(self):
        self.refused('not of the same run', status='0')
        self.temp.cleanup()
        self.temp = tempfile.TemporaryDirectory()
        self.directory = Path(self.temp.name)
        self.file = self.directory / 'translation.fingerprint'
        self.refused('not of the same run', status='2')

    def test_missing_totals_are_refused(self):
        self.refused('no Catch2 totals', log=BANNER + 'case.cpp:971: FAILED:\n')

    def test_repeated_totals_are_refused(self):
        self.refused('more than one Catch2 totals block', log=KNOWN_FAILURE + KNOWN_FAILURE)

    def test_totals_not_in_catch2_form_are_refused(self):
        self.refused("not in Catch2's form",
                     log=BANNER + 'test cases: 3 passed, 1 failed\nassertions: 8 | 7 passed | 1 failed\n')

    def test_an_empty_selection_is_refused(self):
        log = BANNER + "No test cases matched '[.native-shader-captured]'\n" + '=' * 79 + '\nNo tests ran\n'
        self.refused('no test case was selected', log=log, status='2')

    def test_another_number_of_test_cases_is_refused(self):
        self.refused('the wrapper expects 4', cases=4)

    def test_a_report_without_a_closing_line_is_refused(self):
        closing = dict(CLOSING)
        del closing['fs,gs,vs']
        self.refused('no closing line for fs,gs,vs', closing=closing)

    def test_a_closing_line_whose_counts_disagree_is_refused(self):
        for family, counts, reason in (
                ('cs', 'read=2 skipped=0 translated=1 emitted=2 refused=1', 'emitted 2, 1 module(s) on disk'),
                ('ms,ts', 'read=1 skipped=0 translated=2 emitted=1 refused=0', 'translated 2, the report has 1'),
                ('fs,gs,vs', 'read=3 skipped=1 translated=1 emitted=1 refused=0', 'read 3, the archive has 2')):
            with self.subTest(family=family):
                directory = Path(tempfile.mkdtemp(dir=self.directory))
                code, text = measurer('write', make_run(directory, closing=dict(CLOSING, **{family: counts})),
                                      directory / 'out')
                self.assertEqual(code, fingerprint.INVALID, text)
                self.assertIn(f'the closing line of {family} does not agree', text)
                self.assertIn(reason, text)

    def test_a_failed_case_without_refused_programs_is_refused(self):
        closing = dict(CLOSING, cs='read=2 skipped=0 translated=1 emitted=1 refused=0')
        self.refused('failed for another reason', closing=closing)

    def test_validity_comes_before_the_revision(self):
        # A fingerprint of another revision makes check say "regenerate" and exit 0 for a valid run; an invalid run is
        # refused all the same.
        code, text = measurer('write', make_run(self.directory), self.file)
        self.assertEqual(code, 0, text)
        old = self.file.read_text(encoding='utf-8').replace('translation_revision ', 'translation_revision 1', 1)
        self.file.write_text(old, encoding='utf-8')
        code, text = measurer('check', self.directory / 'run', self.file)
        self.assertEqual(code, 0, text)
        (self.directory / 'run' / 'status.txt').write_text('139\n', encoding='utf-8')
        for mode in ('check', 'check-modules'):
            code, text = measurer(mode, self.directory / 'run', self.file)
            self.assertEqual(code, fingerprint.INVALID, text)
            self.assertIn('killed by a signal', text)


if __name__ == '__main__':
    unittest.main()
