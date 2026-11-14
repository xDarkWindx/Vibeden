# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of logs_index.py --check (docs/logs/README.md Logs.1 and Logs.2: Logs-B1, Logs-B2, Logs-D1).

Each case builds a scratch docs/logs with one valid run and breaks one thing, then runs the real script with --root.
What is under test is that a broken file is never accepted in silence: it is a PROBLEM (exit 1) or a named warning.

  python3 -I tools/logs-index/test_logs_index.py [-v]
  LOGS_INDEX=<path to a mutated copy> python3 -I tools/logs-index/test_logs_index.py   (how the mutations are applied)
"""
import gzip
import os
import subprocess
import sys
import tempfile
import unittest

SCRIPT = os.environ.get('LOGS_INDEX') or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'logs_index.py')
FOLDER = '2026-01-01-case-abcdef0'
RUN = '20260101-120000_Main_base_abcdef0.txt'
GOOD_CSV = ('# frametimes: commit=abcdef0 key=X sessao=1\nt_ms,frametime_ms\n0.000,\n16.667,16.667\n33.334,16.667\n'
            '# fim linhas=3 descartados=0\n')
INFO = '# Commit: abcdef0123456789\n# BuildType: Release\n'


class LogsIndexCheck(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = os.path.join(self.tmp.name, 'docs', 'logs')
        self.dir = os.path.join(self.root, FOLDER)
        os.makedirs(self.dir)
        with open(os.path.join(self.root, 'README.md'), 'w') as file:
            file.write(f'| `{FOLDER}/` | case | seção |\n')
        with gzip.open(os.path.join(self.dir, RUN + '.gz'), 'wt') as file:
            file.write('[    1.0] Booting game: 04007EF01F8AE000\n')
        self.put(RUN + '.info', INFO)
        self.put(RUN + '.frametimes1.csv', GOOD_CSV)

    def tearDown(self):
        self.tmp.cleanup()

    def put(self, name, text, mode='w'):
        with open(os.path.join(self.dir, name), mode) as file:
            file.write(text)

    def check(self):
        done = subprocess.run([sys.executable, '-I', SCRIPT, '--check', '--root', self.root],
                              capture_output=True, text=True)
        with open(os.path.join(self.root, 'INDEX.md'), encoding='utf-8') as file:
            index = file.read()
        return done.returncode, done.stdout, index

    def test_valid_run(self):
        code, out, index = self.check()
        self.assertEqual(code, 0, out)
        self.assertNotIn('PROBLEM', out)
        self.assertNotIn('no frame CSV', out)
        self.assertIn('| 2 | 60.0 |', index)  # two frametimes (the first row has none), 16.667 ms

    def test_missing_csv_is_a_warning(self):
        os.remove(os.path.join(self.dir, RUN + '.frametimes1.csv'))
        code, out, _ = self.check()
        self.assertEqual(code, 0, out)
        self.assertIn(f'warning: no frame CSV: {FOLDER}/{RUN}.gz', out)

    def test_corruption_after_a_valid_interval(self):
        self.put(RUN + '.frametimes1.csv', GOOD_CSV.replace('33.334,16.667', '33.334,BROKEN'))
        code, out, index = self.check()
        self.assertEqual(code, 1, out)
        self.assertIn('PROBLEM: broken frame CSV', out)
        self.assertIn('line 5', out)
        self.assertIn('— | — | — | —', index)  # no partial numbers published

    def test_row_with_wrong_field_count(self):
        self.put(RUN + '.frametimes1.csv', GOOD_CSV.replace('33.334,16.667', '33.334,16.667,9'))
        code, out, _ = self.check()
        self.assertEqual(code, 1, out)
        self.assertIn('broken frame CSV', out)

    def test_empty_frametime_only_allowed_on_the_first_row(self):
        self.put(RUN + '.frametimes1.csv', GOOD_CSV.replace('16.667,16.667\n33', '16.667,\n33'))
        code, out, _ = self.check()
        self.assertEqual(code, 1, out)
        self.assertIn('broken frame CSV', out)

    def assert_broken(self, csv_text, name='.frametimes1.csv'):
        self.put(RUN + name, csv_text)
        code, out, index = self.check()
        self.assertEqual(code, 1, out)
        self.assertIn('broken frame CSV', out)
        self.assertIn('— | — | — | —', index)

    def test_non_finite_and_non_writer_numbers_are_refused(self):
        # Logs-B1 by format (Logs.5): float() accepts all of these, MsText never prints them.
        for bad in ('NaN', 'inf', '-inf', '1e1', '-16.667', '16.6', '+16.667', ''):
            with self.subTest(frametime=bad):
                self.assert_broken(GOOD_CSV.replace('33.334,16.667', f'33.334,{bad}'))
        for bad in ('NaN', 'inf', '1e1', '-33.334', '33'):
            with self.subTest(timestamp=bad):
                self.assert_broken(GOOD_CSV.replace('33.334,16.667', f'{bad},16.667'))

    def test_non_finite_timestamp_on_the_first_data_row(self):
        self.assert_broken(GOOD_CSV.replace('0.000,\n', 'NaN,\n'))
        self.assert_broken(GOOD_CSV.replace('0.000,\n', 'inf,\n'))

    def test_second_smaller_csv_broken_is_named(self):
        self.put(RUN + '.frametimes2.csv', 't_ms,frametime_ms\n0.000,\n16.667,16.667\n33.334,BROKEN\n')
        code, out, index = self.check()
        self.assertEqual(code, 1, out)
        self.assertIn(f'PROBLEM: broken frame CSV: {FOLDER}/{RUN}.frametimes2.csv', out)
        self.assertIn('— | — | — | —', index)

    def test_two_valid_csvs_publish_the_numbers_of_the_largest(self):
        self.put(RUN + '.frametimes2.csv', 't_ms,frametime_ms\n0.000,\n20.000,20.000\n')
        code, out, index = self.check()
        self.assertEqual(code, 0, out)
        self.assertIn('| 2 | 60.0 |', index)

    def test_unreadable_gzip_with_a_run_name(self):
        self.put(RUN + '.gz', 'not gzip')
        code, out, _ = self.check()
        self.assertEqual(code, 1, out)
        self.assertIn(f'PROBLEM: unreadable: {FOLDER}/{RUN}.gz', out)

    def test_unreadable_gzip_with_an_unexpected_name(self):
        self.put('broken.txt.gz', 'not gzip')
        code, out, _ = self.check()
        self.assertEqual(code, 1, out)
        self.assertIn(f'PROBLEM: unreadable: {FOLDER}/broken.txt.gz', out)

    def test_readable_gzip_with_an_unexpected_name_is_a_named_warning(self):
        with gzip.open(os.path.join(self.dir, 'stray.txt.gz'), 'wt') as file:
            file.write('hello\n')
        code, out, _ = self.check()
        self.assertEqual(code, 0, out)
        self.assertIn(f'warning: file name not recognised (not a run, profile or attachment): {FOLDER}/stray.txt.gz', out)

    def test_auxiliary_files_are_accepted_without_a_warning(self):
        with gzip.open(os.path.join(self.dir, 'anexo-outro-log.txt.gz'), 'wt') as file:
            file.write('hello\n')
        self.put(RUN + '.frametimes2.csv', GOOD_CSV.replace('33.334', '33.335'))
        code, out, _ = self.check()
        self.assertEqual(code, 0, out)
        self.assertNotIn('not recognised', out)

    def test_empty_info_warns_that_the_commit_comes_from_the_name(self):
        self.put(RUN + '.info', '')
        code, out, index = self.check()
        self.assertEqual(code, 0, out)
        self.assertIn(f'warning: .info without a commit, the commit comes from the file name: {FOLDER}/{RUN}.gz', out)
        self.assertIn('`abcdef0`', index)


if __name__ == '__main__':
    unittest.main()
