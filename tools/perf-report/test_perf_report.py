#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Self-check of perf_report.py (docs/perf-ledger.md 3, items 6 and 7): synthetic log/CSV pairs.

Run: python3 -I tools/perf-report/test_perf_report.py
"""
import os
import sys
import tempfile
import types
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import perf_report  # noqa: E402

WINDOW_US = 4_000_000


def csv_text(intervals_ms):
    rows = ['# frametimes: commit=test key=EDEN_BACK_THREAD_STATS window_us=4000000 max_samples=4194304 sessao=1',
            't_ms,frametime_ms', '0.000,']
    t = 0
    for ms in intervals_ms:
        t += round(ms * 1000)
        rows.append(f'{t / 1000:.3f},{ms:.3f}')
    return '\n'.join(rows) + '\n'


def window_line(time_s, index, seconds, n, longest):
    return (f'[{time_s:12.6f}] Render.Vulkan <Info> video_core\\frame_stats_session.cpp:211:OnPresent: [FrameStats] '
            f'#{index} {seconds:.3f} s: {n} intervalos, {n / seconds:.1f} FPS, medio 50.0 ms, mediana 50.0 ms, '
            f'p99 50.0 ms, max {longest:.1f} ms, 1% low 1.0 FPS (media dos 1 piores), 0 intervalos > 2x mediana (1.0 ms)')


def log_lines(first_present_s, windows, reports_until=40):
    """A log whose first present is at first_present_s and whose closed windows are (seconds, n, longest ms)."""
    lines = [f'[{0.5:12.6f}] Render.Vulkan <Info> video_core\\frame_stats_session.cpp:159:Begin: [FrameStats] ligado: '
             'sessao 1, cadencia; janela 4 s, teto 4194304 amostras, csv em x']
    t = first_present_s
    for index, (seconds, n, longest) in enumerate(windows, 1):
        t += seconds
        lines.append(window_line(t, index, seconds, n, longest))
    for r in range(5, reports_until, 4):
        lines.append(f'[{r:12.6f}] HW.GPU <Info> x: Back thread: 50000 draws/s; busy 50.0%, other busy 10.0%')
    lines.sort(key=lambda line: float(line[1:13]))
    return lines


def consistent_pair(first_present_s=1.0):
    """60 ms frames with one 600 ms frame per window: the log lines are what the recorder would print."""
    intervals = []
    for _ in range(8):
        intervals += [600.0] + [60.0] * 57
    times, ivals, _ = perf_report.read_csv_text(csv_text(intervals))
    windows = [((c - o) / 1e6, n, m) for o, c, n, m in perf_report.replay_windows(times, ivals, WINDOW_US)]
    return log_lines(first_present_s, windows), intervals


def reviewer_counterexample():
    """Perf-B1 (perf-ledger.md 3, item 7): the log claims 4 s windows of 80 intervals with a 600 ms max; the CSV is
    internally consistent but alternates 3.750 s and 4.250 s batches of 80 intervals, so its real first window closes at
    4.350 s with 81 intervals."""
    intervals = []
    for k in range(8):
        total = 3750.0 if k % 2 == 0 else 4250.0
        intervals += [600.0] + [(total - 600.0) / 79] * 79
    return log_lines(1.0, [(4.0, 80, 600.0)] * 8), intervals


class CheckCsv(unittest.TestCase):
    def check(self, lines, intervals):
        times, ivals, window = perf_report.read_csv_text(csv_text(intervals))
        return perf_report.check_csv(lines, times, ivals, window)

    def test_consistent_pair_passes_and_finds_the_first_present(self):
        lines, intervals = consistent_pair(first_present_s=7.25)
        origin, notes, ok = self.check(lines, intervals)
        self.assertTrue(ok, notes)
        self.assertAlmostEqual(origin, 7.25, delta=0.001)

    def test_reviewer_counterexample_fails(self):
        lines, intervals = reviewer_counterexample()
        _, notes, ok = self.check(lines, intervals)
        self.assertFalse(ok, notes)
        self.assertIn('SELF-CHECK FAILED', notes[0])

    def test_a_window_end_moved_by_5_ms_fails(self):
        # Interval 57 closes window 1 and interval 60 is inside window 2: same counts, same longest interval, same
        # total; only the end of window 1 moves, by 5 ms.
        lines, intervals = consistent_pair()
        intervals[57] += 5.0
        intervals[60] -= 5.0
        _, notes, ok = self.check(lines, intervals)
        self.assertFalse(ok, notes)
        self.assertIn('the CSV gives 58 intervals, 4.025 s, max 600.0 ms', notes[0])

    def test_a_different_longest_interval_fails(self):
        # Same counts and window ends; the longest interval of window 1 is 599.5 ms instead of 600.
        lines, intervals = consistent_pair()
        intervals[0] -= 0.5
        intervals[1] += 0.5
        _, notes, ok = self.check(lines, intervals)
        self.assertFalse(ok, notes)
        self.assertIn('the CSV gives 58 intervals, 4.020 s, max 599.5 ms', notes[0])

    def test_log_clock_off_by_more_than_the_tolerance_fails(self):
        lines, intervals = consistent_pair()
        k = next(k for k, line in enumerate(lines) if '[FrameStats] #' in line)
        stamp = float(lines[k][1:13])
        lines[k] = f'[{stamp + 0.5:12.6f}]' + lines[k][14:]  # one window line printed 0.5 s late
        lines.sort(key=lambda line: float(line[1:13]))
        _, notes, ok = self.check(lines, intervals)
        self.assertFalse(ok, notes)

    def test_analyse_rejects_the_counterexample_end_to_end(self):
        lines, intervals = reviewer_counterexample()
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(lines) + '\n')
            with open(log + '.frametimes1.csv', 'w', encoding='utf-8') as handle:
                handle.write(csv_text(intervals))
            args = types.SimpleNamespace(start=4.0, end=33.0, threshold=40000)
            text, ok = perf_report.analyse(log, args)
        self.assertFalse(ok, text)
        self.assertIn('SELF-CHECK FAILED', text)


if __name__ == '__main__':
    unittest.main()
