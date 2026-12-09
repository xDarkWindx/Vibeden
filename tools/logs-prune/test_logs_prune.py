# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of logs_prune.py: which saved runs stay and which go, in a folder and in a commit of the logs branch.

Each case builds scratch runs and runs the real script. What is under test is the rule (repeats of a build and arm,
the working set per game, the performance history outside it) and that the tool removes nothing it did not say, and
nothing at all on --dry-run or on an error.

  python3 -I tools/logs-prune/test_logs_prune.py [-v]
  LOGS_PRUNE=<path to a mutated copy> python3 -I tools/logs-prune/test_logs_prune.py   (how the mutations are applied)
"""
import os
import subprocess
import sys
import tempfile
import unittest

SCRIPT = os.environ.get('LOGS_PRUNE') or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'logs_prune.py')
GAME_A = '0400486024DEC000'
GAME_B = '04007EF01F8AE000'
GAME_Z = '0100000000000000'
ARM = {'EDEN_BACK_THREAD_STATS': '2', 'EDEN_POLICY': 'some_policy=on'}  # an experiment: never history
BASELINE = {'EDEN_BACK_THREAD_STATS': '2', 'EDEN_NX2_DEBUG_SERVER': '127.0.0.1:6545'}
TAILS = ('', '.info', '.frametimes1.csv')


def log_text(titles, host, name='Some Game'):
    lines = [f'[   0.000863] Frontend <Info> qt_common\\qt_common.cpp:260:Init: Host CPU: {host}      | AVX2 | FMA\n']
    lines += [f'[   1.000000] Frontend <Info> yuzu\\main_window.cpp:2579:BootGame: Booting game: {title} | '
              f'{name} (64-bit) | \n' for title in titles]
    return ''.join(lines) + 'tail\n'


def info_text(commit, variables):
    lines = ['﻿# Vibeden run: tree=Main exe=vibeden.exe profile=custom', f'# Commit:    {commit}' + '0' * 33,
             '# Branch:    dev']
    lines += [f'# {name}={value}' for name, value in sorted(variables.items())]
    return '\r\n'.join(lines) + '\r\n#\r\n'


def prune(*args, interpreter=(), env=None):
    return subprocess.run([sys.executable, '-I', *interpreter, SCRIPT, *args], capture_output=True, text=True, env=env)


class Runs:
    """Scratch runs under self.base; a second is also the default commit, so two runs differ unless a case says so."""

    def write(self, path, text, mtime=None):
        full = os.path.join(self.base, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, 'w', encoding='utf-8', newline='') as file:
            file.write(text)
        if mtime is not None:
            os.utime(full, (mtime, mtime))

    def add_run(self, second, *titles, day='20260101', commit=None, variables=ARM, csv=True, info=True,
                host='CPU One', profile='custom', folder='', name='Some Game'):
        commit = commit or f'{second:07x}'
        path = f'{folder}{day}-{second:06d}_Main_{profile}_{commit}.txt'
        self.write(path, log_text(titles, host, name))
        if info:
            self.write(path + '.info', info_text(commit, variables))
        if csv:
            self.write(path + '.frametimes1.csv', 't_ms,frametime_ms\n')
        return path

    def close_round(self):
        """A run of another game on a later day: the runs of a case are then not the round in progress."""
        self.add_run(0, GAME_Z, day='20270101', profile='sentinel')

    def fill_working_set(self, title=GAME_A, first=100):
        """Eight newer arms: whatever is older stays only by the history."""
        return [self.add_run(second, title, day='20260201') for second in range(first, first + 8)]


class FolderCase(Runs, unittest.TestCase):
    def tearDown(self):
        self.tmp.cleanup()

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.base = self.tmp.name
        self.close_round()

    def left(self):
        return sorted(name for name in os.listdir(self.base)
                      if os.path.isfile(os.path.join(self.base, name)) and '_sentinel_' not in name)

    def run_ok(self, *args):
        result = prune('folder', self.base, *args)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result

    def test_newest_runs_of_a_game_stay_with_their_sidecars(self):
        names = [self.add_run(second, GAME_A) for second in range(1, 11)]
        result = self.run_ok()
        self.assertEqual(self.left(), sorted(name + tail for name in names[2:] for tail in TAILS))
        self.assertIn('8 working (0 of the last 24 h) + 0 history of 10 run(s)', result.stdout)
        self.assertEqual(result.stdout.strip().splitlines()[-1], 'RESULT removed=6')

    def test_a_title_the_output_cannot_encode_does_not_stop_the_pruning(self):
        # What a pipe is on Windows (the ANSI code page), had here with the C locale: ASCII output.
        names = [self.add_run(second, GAME_A, name='Pok\u00e9mon \u30bc') for second in range(1, 11)]
        result = prune('folder', self.base, interpreter=('-X', 'utf8=0'), env={**os.environ, 'LC_ALL': 'C'})
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('Pok\\xe9mon \\u30bc', result.stdout)
        self.assertEqual(result.stdout.strip().splitlines()[-1], 'RESULT removed=6')
        self.assertNotIn(names[0], self.left())

    def test_each_game_has_its_own_count(self):
        a_runs = [self.add_run(second, GAME_A) for second in range(1, 18, 2)]  # 9 runs of A
        b_runs = [self.add_run(second, GAME_B) for second in (2, 4, 6)]
        self.run_ok()
        left = self.left()
        self.assertNotIn(a_runs[0], left)
        for name in a_runs[1:] + b_runs:
            self.assertIn(name, left)

    def test_keep_option_and_title_id_case(self):
        names = [self.add_run(1, GAME_A), self.add_run(2, GAME_A.lower()), self.add_run(3, GAME_A)]
        self.run_ok('--keep', '2')
        self.assertNotIn(names[0], self.left())
        self.assertIn(names[1], self.left())
        self.assertIn(names[2], self.left())

    def test_working_set_is_per_game_whatever_the_machine(self):
        one = [self.add_run(second, GAME_A, host='CPU One') for second in range(1, 6)]
        two = [self.add_run(second, GAME_A, host='CPU Two') for second in range(6, 11)]
        self.run_ok()
        left = self.left()
        self.assertNotIn(one[0], left)
        self.assertNotIn(one[1], left)
        for name in one[2:] + two:
            self.assertIn(name, left)

    def test_run_of_two_games_stays_while_either_keeps_it(self):
        shared = self.add_run(1, GAME_A, GAME_B)  # the oldest of A, the only one of B
        for second in range(2, 11):
            self.add_run(second, GAME_A)
        self.run_ok()
        left = self.left()
        self.assertIn(shared, left)
        self.assertIn(shared + '.info', left)
        self.assertNotIn('20260101-000002_Main_custom_0000002.txt', left)  # A still keeps only its newest 8

    def test_run_without_a_game_goes(self):
        kept = self.add_run(1, GAME_A)
        menu = self.add_run(2)
        result = self.run_ok()
        self.assertEqual(self.left(), sorted(kept + tail for tail in TAILS))
        self.assertIn('no game booted: 0 of 1 run(s) kept (those of the last 24 h)', result.stdout)
        self.assertNotIn(menu, self.left())

    def test_repeat_of_a_build_and_arm_goes_even_below_the_count(self):
        runs = [self.add_run(second, GAME_A, commit='abcdef0') for second in (1, 2, 3)]
        other_arm = self.add_run(4, GAME_A, commit='abcdef0', variables=dict(ARM, EDEN_POLICY='some_policy=off'))
        result = self.run_ok()
        self.assertEqual(self.left(), sorted(name + tail for name in (runs[2], other_arm) for tail in TAILS))
        self.assertIn('2 older repeat(s) of a build and arm', result.stdout)

    def test_same_build_and_arm_on_another_machine_is_not_a_repeat(self):
        one = self.add_run(1, GAME_A, commit='abcdef0', host='CPU One')
        two = self.add_run(2, GAME_A, commit='abcdef0', host='CPU Two')
        self.run_ok()
        self.assertIn(one, self.left())
        self.assertIn(two, self.left())

    def test_without_info_the_arm_is_the_profile_and_commit_of_the_name(self):
        old = self.add_run(1, GAME_A, commit='abcdef0', info=False, profile='base')
        new = self.add_run(2, GAME_A, commit='abcdef0', info=False, profile='base')
        other = self.add_run(3, GAME_A, commit='abcdef0', info=False, profile='medio')
        self.run_ok()
        left = self.left()
        self.assertNotIn(old, left)
        self.assertIn(new, left)
        self.assertIn(other, left)

    def test_history_stays_outside_the_count(self):
        history = [self.add_run(second, GAME_A, day=f'2025120{second}', variables=BASELINE) for second in (1, 2, 3)]
        arms = [self.add_run(second, GAME_A, day='20260101') for second in range(10, 19)]  # 9 arms
        result = self.run_ok()
        left = self.left()
        for name in history + arms[1:]:
            self.assertIn(name, left)
        self.assertNotIn(arms[0], left)
        self.assertIn('8 working (0 of the last 24 h) + 3 history of 12 run(s)', result.stdout)

    def test_history_needs_baseline_variables_and_a_frame_csv(self):
        self.fill_working_set()
        measured = self.add_run(1, GAME_A, day='20251201', variables=BASELINE)
        no_csv = self.add_run(2, GAME_A, day='20251202', variables=BASELINE, csv=False)
        arm = self.add_run(3, GAME_A, day='20251203')
        no_info = self.add_run(4, GAME_A, day='20251204', info=False)
        self.run_ok()
        left = self.left()
        self.assertIn(measured, left)
        for name in (no_csv, arm, no_info):
            self.assertNotIn(name, left)

    def test_history_keeps_one_run_a_day(self):
        self.fill_working_set()
        morning = self.add_run(1, GAME_A, day='20251201', variables=BASELINE)
        evening = self.add_run(2, GAME_A, day='20251201', variables=BASELINE)
        self.run_ok()
        self.assertNotIn(morning, self.left())
        self.assertIn(evening, self.left())

    def test_history_is_per_machine(self):
        self.fill_working_set()
        one = self.add_run(1, GAME_A, day='20251201', variables=BASELINE, host='CPU One')
        two = self.add_run(2, GAME_A, day='20251201', variables=BASELINE, host='CPU Two')
        self.run_ok()
        self.assertIn(one, self.left())
        self.assertIn(two, self.left())

    def test_history_older_than_fourteen_days_keeps_one_run_a_week(self):
        self.fill_working_set()
        # 2025-12-01 is a Monday: the two oldest days share an ISO week, the fourteen after them are the recent ones.
        days = [f'202512{day:02d}' for day in range(1, 17)]
        runs = [self.add_run(index + 1, GAME_A, day=day, variables=BASELINE) for index, day in enumerate(days)]
        self.run_ok()
        left = self.left()
        self.assertNotIn(runs[0], left)
        for name in runs[1:]:
            self.assertIn(name, left)

    def test_runs_of_the_last_day_all_stay_and_count_for_the_working_set(self):
        today = [self.add_run(second, GAME_A, day='20270101', commit='abcdef0') for second in range(1, 6)]  # repeats
        older = [self.add_run(second, GAME_A, day='20261230') for second in range(1, 7)]
        result = self.run_ok()
        left = self.left()
        for name in today + older[3:]:
            self.assertIn(name, left)
        for name in older[:3]:
            self.assertNotIn(name, left)
        self.assertIn('8 working (5 of the last 24 h)', result.stdout)

    def test_a_round_above_the_count_stays_whole_while_it_is_recent(self):
        today = [self.add_run(second, GAME_A, day='20270101') for second in range(1, 13)]
        older = self.add_run(1, GAME_A, day='20261230')
        self.run_ok()
        left = self.left()
        for name in today:
            self.assertIn(name, left)
        self.assertNotIn(older, left)

    def test_a_session_across_midnight_is_one_session(self):
        # The newest run is at 02:00:00: the 24 h before it reach back to 02:00:00 of the day before, not to midnight.
        night = self.add_run(20000, GAME_A, day='20270102', commit='abcdef0')
        evening = [self.add_run(213000 + index, GAME_A, day='20270101', commit='abcdef0') for index in range(10)]
        inside = self.add_run(20001, GAME_A, day='20270101', commit='abcdef0')
        outside = self.add_run(20000, GAME_A, day='20270101', commit='abcdef0')
        result = self.run_ok()
        left = self.left()
        for name in [night, inside] + evening:  # repeats of one build and arm, above the count: all of the session
            self.assertIn(name, left)
        self.assertNotIn(outside, left)
        self.assertIn('12 working (12 of the last 24 h)', result.stdout)

    def test_keep_days_widens_what_is_never_removed(self):
        def build():
            self.add_run(120000, GAME_A, day='20270104', commit='abcdef0')
            return ([self.add_run(100000 + index, GAME_A, day='20270102', commit='abcdef0') for index in range(10)],
                    self.add_run(100000, GAME_A, day='20270101', commit='abcdef0'))
        two_days_ago, three_days_ago = build()
        result = self.run_ok('--keep-days', '3')
        left = self.left()
        for name in two_days_ago:
            self.assertIn(name, left)
        self.assertNotIn(three_days_ago, left)
        self.assertIn('the last 72 h whole', result.stdout)
        self.assertIn('11 working (11 of the last 72 h)', result.stdout)
        # with the default of one day the same runs are repeats of a build and arm: only the newest stays
        self.run_ok()
        left = self.left()
        self.assertEqual(sum(name in left for name in two_days_ago), 0)

    def test_a_recent_run_without_a_game_stays(self):
        # A start that failed and the output of the tests are what a debugging session is about.
        failed = self.add_run(5, day='20270101', profile='play', csv=False)
        tests = self.add_run(6, day='20270101', profile='tests', csv=False, info=False)
        old = self.add_run(7, day='20261230', profile='tests', csv=False, info=False)
        result = self.run_ok()
        left = self.left()
        for name in (failed, failed + '.info', tests):
            self.assertIn(name, left)
        self.assertNotIn(old, left)
        self.assertIn('no game booted: 2 of 3 run(s) kept (those of the last 24 h)', result.stdout)

    def test_a_name_that_is_no_date_is_another_file_and_stops_nothing(self):
        names = [self.add_run(second, GAME_A) for second in range(1, 11)]
        self.write('20261340-256199_Main_custom_abcdef0.txt', log_text([GAME_A], 'CPU One'))
        result = self.run_ok()
        left = self.left()
        self.assertIn('20261340-256199_Main_custom_abcdef0.txt', left)
        self.assertNotIn(names[0], left)
        self.assertIn('other files (not of a run): 1 of 1 kept', result.stdout)
        self.assertIn('of 11 run(s) stay', result.stdout)

    def test_keep_days_below_one_is_refused(self):
        result = prune('folder', self.base, '--keep-days', '0')
        self.assertEqual(result.returncode, 2)
        self.assertNotIn('RESULT', result.stdout)

    def test_other_files_keep_the_newest_and_orphan_sidecars_go(self):
        self.add_run(1, GAME_A)
        for index in range(10):
            self.write(f'profile{index}.json', '{}', mtime=1_700_000_000 + index)
        self.write('20260101-000099_Main_base_abcdef0.txt.info', '# info of a run that is gone\n')
        result = self.run_ok()
        left = self.left()
        self.assertNotIn('profile0.json', left)
        self.assertNotIn('profile1.json', left)
        for index in range(2, 10):
            self.assertIn(f'profile{index}.json', left)
        self.assertNotIn('20260101-000099_Main_base_abcdef0.txt.info', left)
        self.assertIn('sidecars without their run: 0 of 1', result.stdout)

    def test_dry_run_removes_nothing_and_says_what_would_go(self):
        names = [self.add_run(second, GAME_A) for second in range(1, 11)]
        before = self.left()
        result = self.run_ok('--dry-run')
        self.assertEqual(self.left(), before)
        self.assertIn(f'would remove {names[0]}', result.stdout)
        self.assertEqual(result.stdout.strip().splitlines()[-1], 'RESULT unchanged')

    def test_nothing_to_remove_is_unchanged(self):
        self.add_run(1, GAME_A)
        before = self.left()
        result = self.run_ok()
        self.assertEqual(self.left(), before)
        self.assertEqual(result.stdout.strip().splitlines()[-1], 'RESULT unchanged')

    def test_subfolders_are_left_alone(self):
        inner = self.add_run(1, folder='archived/')
        self.run_ok()
        self.assertTrue(os.path.exists(os.path.join(self.base, inner)))

    def test_missing_folder_is_an_error(self):
        result = prune('folder', os.path.join(self.base, 'nope'))
        self.assertEqual(result.returncode, 2)
        self.assertIn('ERROR', result.stderr)
        self.assertNotIn('RESULT', result.stdout)


class BranchCase(Runs, unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.base = self.tmp.name
        self.git('init', '-q', '-b', 'logs')
        self.add_run(0, GAME_Z, day='20270101', profile='sentinel', folder='2027-01-01/')

    def tearDown(self):
        self.tmp.cleanup()

    def git(self, *command):
        result = subprocess.run(['git', '-C', self.base, '-c', 'user.name=t', '-c', 'user.email=t@t.invalid',
                                 *command], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.strip()

    def commit(self):
        self.git('add', '-A')
        self.git('commit', '-q', '-m', 'logs: test')
        return self.git('rev-parse', 'HEAD')

    def files(self, rev):
        return sorted(path for path in self.git('ls-tree', '-r', '--name-only', rev).splitlines()
                      if '_sentinel_' not in path)

    def test_commit_on_top_without_what_goes(self):
        old = [self.add_run(second, GAME_A, folder='2026-01-01/') for second in (1, 2)]
        new = [self.add_run(second, GAME_A, folder='2026-01-02/') for second in range(3, 11)]
        other = self.add_run(5, GAME_B, folder='2026-01-01/', commit='fedcba9')
        history = self.add_run(2, GAME_A, day='20251201', folder='2025-12-01/', variables=BASELINE)
        repeat = self.add_run(1, GAME_A, day='20251201', folder='2025-12-01/', variables=BASELINE,
                              commit='0000002', csv=False)  # the same build and arm, earlier that day
        self.write('2026-01-01/vibeden-logs-20260101-000000.zip', 'zip')
        head = self.commit()
        result = prune('branch', '--repo', self.base, '--rev', head, '--loose-keep', '0')
        self.assertEqual(result.returncode, 0, result.stderr)
        last = result.stdout.strip().splitlines()[-1]
        self.assertTrue(last.startswith('RESULT commit='), result.stdout)
        commit = last.split('=', 1)[1]
        self.assertEqual(self.git('rev-parse', commit + '^'), head)
        expected = sorted([path + tail for path in new + [other, history] for tail in TAILS])
        self.assertEqual(self.files(commit), expected)
        for path in old + [repeat]:
            self.assertNotIn(path, self.files(commit))
        # No ref moved, and neither the index nor the working tree of the repository changed.
        self.assertEqual(self.git('rev-parse', 'HEAD'), head)
        self.assertEqual(self.git('status', '--porcelain'), '')
        self.assertIn('drop 3 run(s), 9 file(s)', self.git('log', '-1', '--format=%s', commit))

    def test_a_push_keeps_its_own_runs_whatever_they_are(self):
        # What a push adds is of the last day: a start that failed, the output of the tests and the repeats of a
        # session stay in the commit that carries the removal of the old ones.
        old = [self.add_run(second, GAME_A, folder='2026-01-01/') for second in range(1, 11)]
        failed = self.add_run(1, day='20270101', folder='2027-01-01/', profile='play', csv=False)
        tests = self.add_run(2, day='20270101', folder='2027-01-01/', profile='tests', csv=False, info=False)
        session = [self.add_run(second, GAME_A, day='20270101', folder='2027-01-01/', commit='abcdef0')
                   for second in range(3, 15)]
        head = self.commit()
        result = prune('branch', '--repo', self.base, '--rev', head)
        self.assertEqual(result.returncode, 0, result.stderr)
        commit = result.stdout.strip().splitlines()[-1].split('=', 1)[1]
        files = self.files(commit)
        for path in [failed, tests] + session:
            self.assertIn(path, files)
        for path in old:
            self.assertNotIn(path, files)
        self.assertIn('no game booted: 2 of 2 run(s) kept', result.stdout)
        # a wider window, as the caller asks for a local folder, keeps the older days whole too
        wide = prune('branch', '--repo', self.base, '--rev', head, '--keep-days', '400')
        self.assertEqual(wide.stdout.strip().splitlines()[-1], 'RESULT unchanged', wide.stdout)

    def test_nothing_to_remove_makes_no_commit(self):
        self.add_run(1, GAME_A, folder='2026-01-01/')
        head = self.commit()
        result = prune('branch', '--repo', self.base, '--rev', head)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip().splitlines()[-1], 'RESULT unchanged')

    def test_dry_run_makes_no_commit(self):
        runs = [self.add_run(second, GAME_A, folder='2026-01-01/') for second in range(1, 11)]
        head = self.commit()
        before = self.git('count-objects')
        result = prune('branch', '--repo', self.base, '--rev', head, '--dry-run')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip().splitlines()[-1], 'RESULT unchanged')
        self.assertIn('would remove ' + runs[0], result.stdout)
        self.assertEqual(self.git('count-objects'), before)

    def test_unknown_commit_is_an_error(self):
        self.add_run(1, GAME_A, folder='2026-01-01/')
        self.commit()
        result = prune('branch', '--repo', self.base, '--rev', 'refs/heads/nope')
        self.assertEqual(result.returncode, 2)
        self.assertNotIn('RESULT', result.stdout)


if __name__ == '__main__':
    unittest.main()
