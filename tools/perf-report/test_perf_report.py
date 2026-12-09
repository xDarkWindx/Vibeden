#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Self-check of perf_report.py (docs/perf-ledger.md 3, items 6 and 7): synthetic log/CSV pairs.

Run: python3 -I tools/perf-report/test_perf_report.py
"""
import os
import re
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


def rep(t, draws=50000, extra=''):
    return f'[{t:12.6f}] HW.GPU <Info> x: Back thread: {draws} draws/s; busy 50.0%, other busy 10.0%{extra}'


def storage_line(t, clipped=0, unmapped=0, entries=0, wide=None, slot=0):
    # slot: the reason of inventory 7.9.59 (None: a line from before it, which does not have the field)
    slot_text = '' if slot is None else f', slot unmapped {slot}'
    wide_text = '' if wide is None else (f'dispatches with more than 32 storage buffers (7.9.50) {wide}/s, their storage '
                                        f'bindings {wide}/s, of them null 0/s; ')
    return (f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Native storage bindings (7.9.2): 5/s (1/s written, 4/s read), '
            f'written 1.00 MiB/s (1.0 KiB per bound binding), read 1.00 MiB/s; clipped so far {clipped}; null so far: '
            f'unmapped {unmapped}, no contiguous run 0, empty range 0, table holder null 0, table entry unmapped 0, '
            f'table entry null 0{slot_text}; table entries (7.9.42) {entries}/s, of them in GPU-written memory 0/s; {wide_text}'
            'native dispatches recorded 1/s; memo mismatches so far (x): native storage 0, storage resolution 0, uniform 0')


def work_line(t, draws_rej=(0, 0, 0), disp_rej=(0, 0, 0, 0)):
    return (f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Work outcomes: draws recorded 10/s, skipped (async build: '
            f'translating 0/s, not built 0/s), replaced 0/s, rejected (no pipeline {draws_rej[0]}/s, configure '
            f'{draws_rej[1]}/s, exception {draws_rej[2]}/s); dispatches recorded 5/s, rejected (no pipeline '
            f'{disp_rej[0]}/s, configure {disp_rej[1]}/s, grid limit {disp_rej[2]}/s, exception {disp_rej[3]}/s)')


def views_line(t, aspect=0):
    return (f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Back thread tables and ranges: null views of buffer-backed '
            f'records (S13.47): integer format 0/s, no view of the type 0/s, aspect is not depth {aspect}/s, no depth '
            f'comparison 0/s; IsRegionGpuModified 5/s')


def untracked(t, program, in_game, tail=''):
    return (f'[{t:12.6f}] Shader <Warning> video_core\\shader_cache.cpp:50:NoteUntrackedGlobalAccesses: Storage buffer '
            f'failed to track for 5 global accesses of program {program}, and 0 more had no low address to track, '
            f'using global memory fallbacks{tail} (programs in this game: {in_game}; in the process: {in_game})')


def health(lines):
    return '\n'.join(perf_report.health_lines(lines))


class HealthSigns(unittest.TestCase):
    def test_distinct_programs_and_the_emulators_own_count(self):
        # Two lines for the same program and one for another: 2 distinct in 3 lines; the budgeted "in this game"
        # counter is the emulator's own count and can be larger than what was logged.
        text = health([rep(5), untracked(6, 'aaaaaaaaaaaaaaaa', 1), untracked(7, 'bbbbbbbbbbbbbbbb', 2),
                       untracked(8, 'aaaaaaaaaaaaaaaa', 9)])
        self.assertIn('programs with untracked global accesses: 2 distinct in 3 lines (aaaaaaaaaaaaaaaa, bbbbbbbbbbbbbbbb)', text)
        self.assertIn('"in this game", budgeted lines): 9', text)

    def test_sum_of_left_out_and_dynamic_leaves_when_the_line_has_them(self):
        tail = ('; 7 pointer array slots or table entries left out at the storage buffer limit, 3 dynamic pointer leaves '
                'without a descriptor (inventory 7.9.46)')
        text = health([rep(5), untracked(6, 'aaaaaaaaaaaaaaaa', 1, tail), untracked(7, 'bbbbbbbbbbbbbbbb', 2, tail)])
        self.assertIn('left out at the storage buffer limit: 14', text)
        self.assertIn('dynamic pointer leaves without a descriptor: 6', text)
        # an older line without them says nothing about them (not a stats sign: absent is simply zero)
        self.assertNotIn('left out', health([rep(5), untracked(6, 'aaaaaaaaaaaaaaaa', 1)]))

    def test_max_of_a_per_second_value_per_reason(self):
        text = health([rep(5), work_line(6, (0, 0, 0), (0, 3, 0, 0)), work_line(10, (0, 0, 2), (0, 9, 0, 0)),
                       work_line(14, (0, 0, 1), (0, 4, 0, 0))])
        self.assertIn('dispatches rejected, configure: up to 9/s', text)
        self.assertIn('draws rejected, exception: up to 2/s', text)
        self.assertNotIn('draws rejected, no pipeline', text.split('[')[0])  # zero is not shown

    def test_last_value_of_a_so_far_counter(self):
        text = health([rep(5), storage_line(6, clipped=3, unmapped=10), storage_line(10, clipped=5, unmapped=40)])
        self.assertIn('clipped so far: 5 (last value of the counter)', text)
        self.assertIn('null, unmapped: 40 (last value of the counter)', text)

    def test_slot_unmapped_is_its_own_reason_and_absent_in_older_lines(self):
        # Inventory 7.9.59: the reason is last in "null so far"; "null, unmapped" still reads the first reason.
        text = health([rep(5), storage_line(6, unmapped=2), storage_line(10, unmapped=3, slot=6)])
        self.assertIn('null, slot unmapped (7.9.59): 6 (last value of the counter)', text)
        self.assertIn('null, unmapped: 3 (last value of the counter)', text)
        older = health([rep(5), storage_line(6, unmapped=3, slot=None)])
        self.assertIn('not in this log: null, slot unmapped (7.9.59)', older)
        self.assertIn('null, unmapped: 3 (last value of the counter)', older)

    def test_range_is_over_the_reports_where_it_is_not_zero(self):
        text = health([rep(5), storage_line(6, entries=0), storage_line(10, entries=6300), storage_line(14, entries=6800),
                       storage_line(18, entries=0)])
        self.assertIn('table entries (7.9.42): 6300 to 6800/s in 2 of 4 reports', text)

    def test_count_with_the_emulators_running_total(self):
        pool = ('[   9.000000] HW.GPU <Warning> x: VisitImageView: image view index 0x1bc10 is past the pool (limit 0x7fff, '
                'graphics, total {}): the null view is bound; as a header byte offset')
        text = health([rep(5), pool.format(1), pool.format(2), pool.format(4)])
        self.assertIn("image view index past the pool: 3 lines, the emulator's own count 4", text)

    def test_distinct_reasons_of_buffer_backed_entries(self):
        line = ('[   9.000000] Render.Vulkan <Warning> pipeline_helper.h:454:operator (): Buffer-backed texture entry 0 '
                '(CB0+0x520, field 0x0) has format 21; sampling a null view ({}); said once for this combination')
        text = health([rep(5), line.format('aspect is not depth'), line.format('integer format'), line.format('integer format')])
        self.assertIn('Buffer-backed texture entry warnings: 3 lines', text)
        self.assertIn('reasons: 2 distinct in 3 lines (aspect is not depth, integer format)', text)

    def test_absent_is_not_zero(self):
        # Statistics on. A report that has the 7.9.50 fields at zero: not shown, not "absent". One that lacks them:
        # "not in this log".
        with_fields = health([rep(5), storage_line(6, wide=0), views_line(7)])
        self.assertNotIn('7.9.50', with_fields)
        without = health([rep(5), storage_line(6), views_line(7)])
        self.assertIn('not in this log: dispatches with more than 32 storage buffers (7.9.50)', without)
        shown = health([rep(5), storage_line(6, wide=12), views_line(7)])
        self.assertIn('dispatches with more than 32 storage buffers (7.9.50): 12 to 12/s in 1 of 1 reports', shown)

    def test_a_clean_run_says_none_per_group(self):
        text = health([rep(5), storage_line(6, wide=0), work_line(7), views_line(8)])
        for group in ('shaders', 'storage', 'textures'):
            self.assertIn(f'health {group}: none', text)

    def test_the_emulators_health_block_is_printed_when_the_log_has_it(self):
        def block(t, summary, storage):
            prefix = f'[{t:12.6f}] HW.GPU <Info> video_core\\health.cpp:15:ReportHealth: [Health] '
            return [prefix + f'session summary: signs that weigh and are not zero: {summary}',
                    prefix + 'translation: programs said 2; image: untracked_global_access=1/3; precision: none; '
                             'informational: loop_safety_guard=1/5',
                    prefix + f'storage: {storage}', prefix + 'textures: none', prefix + 'rejections: none']
        text = health([rep(5)] + block(90, '1 (storage 1, textures 0, rejections 0, translation image 0)',
                                       'native_null_unmapped=4'))
        self.assertIn('health session summary: signs that weigh and are not zero: 1 (storage 1, textures 0, '
                      'rejections 0, translation image 0)', text)
        self.assertIn('health session translation: programs said 2; image: untracked_global_access=1/3', text)
        self.assertIn('health session storage: native_null_unmapped=4', text)
        self.assertIn('health session textures: none', text)
        self.assertIn('health session rejections: none', text)
        # Two sessions in one log: the last block is the one shown, and the count is said.
        two = health([rep(5)] + block(90, '1 (storage 1, textures 0, rejections 0, translation image 0)',
                                      'native_null_unmapped=4') +
                     block(200, '0 (storage 0, textures 0, rejections 0, translation image 0)', 'none'))
        self.assertIn('health session summary (the last of 2 sessions in the log): signs that weigh and are not zero: 0',
                      two)
        self.assertIn('health session storage: none', two)
        self.assertNotIn('native_null_unmapped=4', two)
        # The old signs are still read beside it.
        self.assertIn('health storage: none', text)

    def test_no_health_block_is_said_not_taken_as_healthy(self):
        text = health([rep(5)])
        self.assertIn('health session: no [Health] block in the log', text)
        self.assertNotIn('health session summary', text)

    def test_statistics_off_is_said_not_printed_as_zeros(self):
        text = health([untracked(6, 'aaaaaaaaaaaaaaaa', 1)])
        self.assertIn('health storage: statistics off', text)
        self.assertIn('programs with untracked global accesses: 1 distinct', text)  # the warnings still count
        self.assertIn('per-second counters not available: statistics off', text)
        self.assertNotIn('draws rejected', text)

    def test_warning_lines_are_counted(self):
        text = health([rep(5), '[   6.0] Shader <Error> x: Software HMMA requires a guaranteed 32-lane subgroup',
                       '[   7.0] Shader <Error> x: Storage buffer limit: 33 storage buffers, at most 32',
                       '[   8.0] Shader <Error> x: Lane operation in a compute program without subgroup operations in that stage',
                       '[   9.0] Shader <Warning> x: ampere frontend: key=1 at 0x0 stage 4 lowers 2 instructions the form check '
                       'flags as their form (policy native_form_bits=warn; programs with such instructions in this game: 6): x'])
        for needle in ('Software HMMA requires: 1 lines', 'Storage buffer limit: 1 lines',
                       'Lane operation without subgroup operations: 1 lines',
                       "form-bit warnings (programs): 1 lines, the emulator's own count 6"):
            self.assertIn(needle, text)

    def test_policies_other_than_default(self):
        line = ('[   4.0] Core <Info> video_core\\gpu.cpp:74:AnnouncePolicy: [Policy] effective: held_write_grain=grain-4 '
                '(origin: default; experimental: x; boundary: process), contained_images=keep (origin: EDEN_POLICY; '
                'experimental: y; boundary: process), native_table_pointers=off (origin: per-game; z)')
        text = health([rep(5), line])
        self.assertIn('contained_images=keep (origin EDEN_POLICY), native_table_pointers=off (origin per-game)', text)
        self.assertNotIn('held_write_grain', text.split('not at their default origin: ')[1].split('\n')[0])
        # the values of all of them, so two builds with other defaults differ even with every origin "default"
        self.assertIn('effective values: held_write_grain=grain-4, contained_images=keep, native_table_pointers=off', text)
        other = health([rep(5), line.replace('held_write_grain=grain-4', 'held_write_grain=grain-8')])
        self.assertIn('held_write_grain=grain-8', other)
        self.assertNotIn('held_write_grain=grain-4', other)
        self.assertIn('no "[Policy] effective" line', health([rep(5)]))
        self.assertIn('not at their default origin: none', health([rep(5), line.replace('EDEN_POLICY', 'default').replace('per-game', 'default')]))

    def test_summary_keeps_the_signs_line_and_adds_the_health_lines(self):
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join([rep(5), '[   6.0] Core <Error> Userspace PANIC at x', storage_line(7, unmapped=2)]) + '\n')
            text = perf_report.summary(log)
        self.assertIn('   signs: 1 userspace panics', text)
        self.assertLess(text.index('   signs:'), text.index('   health shaders:'))
        self.assertIn('null, unmapped: 2', text)


def header(t, n, level, groups='none'):
    return f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Statistics report #{n}: window 4.0 s; level {level}; groups {groups}'


def basic_report(t, n, level='basic', filler=0):
    """A report of the six basic lines (docs/back-thread-split-plan.md 3.29) behind its header; `filler` unrelated lines
    of other threads between the header and the "Back thread:" line."""
    lines = [header(t, n, level)]
    lines += [f'[{t:12.6f}] Service.AM <Info> x: something else {k}' for k in range(filler)]
    lines += [rep(t, 50000).replace('busy 50.0%', 'busy 50.0% (idle 40.0%), prepare draw ...') ,
              f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Back thread draw spans (% of wall time): flush work 0.1%, '
              'query prepare 2.0%, lock wait 1.0%',
              f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Back thread waits: Finish 0.0/s 0 us/s; Wait(tick) on other '
              'threads 1.0/s 3000 us/s (in draw lock 0 us/s)',
              f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Vulkan worker: busy 20.0% (idle 80.0%)',
              f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Split handoffs: front waiting for guest submissions 1 times/s, '
              '2000 us/s, sleeping; publishes 0/s. Split front: 10 drains/s waiting 4000 us/s, ring space 0 us/s',
              f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Cache locks: OnCPUWrite 5/s waiting 1000 us/s; x']
    return lines


def analyse_lines(lines):
    with tempfile.TemporaryDirectory() as folder:
        log = os.path.join(folder, 'run.txt')
        with open(log, 'w', encoding='utf-8') as handle:
            handle.write('\n'.join(lines) + '\n')
        return perf_report.analyse(log, types.SimpleNamespace(start=None, end=None, threshold=40000))


def memory_line(t, used=None, budget=15360, cache=5000, created=30, deleted=20, collector=9, sweep=None):
    """The basic "Video memory" line (back_thread_stats.cpp); used None: the device could not say; sweep None: a log
    before the superseded target sweep (7.10.37), else (deletions/s, MiB/s)."""
    device = f'used {used} of {budget} MiB' if used is not None else 'not available'
    swept = f', by the superseded target sweep {sweep[0]}/s, {sweep[1]} MiB/s' if sweep is not None else ''
    return (f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Video memory: device {device}; texture cache {cache} MiB '
            f'(collector expected 4000, critical 6000 MiB); images created {created}/s, deleted {deleted}/s '
            f'(by the collector {collector}/s{swept})')


class VideoMemory(unittest.TestCase):
    """The "Video memory" line of the report window (basic level): mean and first to last of the device's usage."""

    def run_of(self, used_of, **line):
        lines = []
        for n in range(1, 9):
            lines += basic_report(4.0 * n, n)
            lines.append(memory_line(4.0 * n + 0.001, used=used_of(n), cache=100 * n, **line))
        return analyse_lines(lines)

    def test_a_run_that_fills_the_memory_shows_first_to_last(self):
        text, ok = self.run_of(lambda n: 1000 * n)
        self.assertTrue(ok, text)
        # The window is five reports before the last (the third to the seventh): 3000 .. 7000 MiB, mean 5000.
        self.assertIn('video memory, device used: mean 5000 MiB of 15360 MiB, first 3000 -> last 7000 MiB over 5 reports', text)
        self.assertIn('video memory, texture cache: mean 500 MiB, first 300 -> last 700 MiB '
                      '(collector expected 4000, critical 6000 MiB)', text)
        self.assertIn('video memory, images per second: created 30, deleted 20, of which by the collector 9', text)

    def test_the_superseded_target_sweep_is_read_and_older_lines_still_parse(self):
        text, ok = self.run_of(lambda n: 1000, sweep=(4, 10.5))
        self.assertTrue(ok, text)
        self.assertIn('video memory, images per second: created 30, deleted 20, of which by the collector 9', text)
        self.assertIn('video memory, superseded target sweep: deleted 4.0/s, 10.5 MiB/s over 5 reports', text)
        text, ok = self.run_of(lambda n: 1000)
        self.assertTrue(ok, text)
        self.assertIn('video memory, images per second: created 30', text)
        self.assertNotIn('superseded target sweep', text)

    def test_a_device_that_does_not_answer_says_so(self):
        text, ok = self.run_of(lambda n: None)
        self.assertTrue(ok, text)
        self.assertIn('video memory, device used: not available (not Vulkan, or no VK_EXT_memory_budget)', text)
        self.assertIn('video memory, texture cache: mean 500 MiB', text)

    def test_a_log_before_the_line_says_it_is_not_in_the_log(self):
        text, ok = analyse_lines([line for n in range(1, 9) for line in basic_report(4.0 * n, n)])
        self.assertTrue(ok, text)
        self.assertIn('video memory: not in this log (a build before the Video memory line)', text)
        self.assertNotIn('video memory, device used', text)


class Levels(unittest.TestCase):
    """The levels of the report (docs/back-thread-split-plan.md 3.29, point 5)."""

    def test_the_block_runs_from_one_header_to_the_next(self):
        # Basic reports with 40 lines of other threads inside each: the 32-line window would miss the last lines, the
        # header-delimited block does not.
        lines = [line for n in range(1, 8) for line in basic_report(4.0 * n, n, filler=40)]
        text, ok = analyse_lines(lines)
        self.assertTrue(ok, text)
        self.assertIn('front waiting on the back (split drains): 0.4% of a second', text)
        self.assertIn('guest threads waiting for the cache locks (OnCPUWrite, all threads): 0.1% of a second', text)
        self.assertIn('Vulkan worker busy: 20.0%', text)
        self.assertIn('query prepare span: 2.0%', text)
        # The line of PrepareCounter (Sample segments) is not in the basic level: said, not dropped, with the level that
        # prints it (back-thread-split-plan.md 3.38).
        self.assertIn('PrepareCounter (occlusion segments): not in this log (level basic, groups none; ask for level medium)',
                      text)

    def test_a_block_does_not_borrow_from_the_next_report(self):
        # The Cache locks line of each report is missing; at level full the figure is simply absent (as before the
        # levels), and the next report's line is not taken for this one.
        lines = []
        for n in range(1, 8):
            lines += [line for line in basic_report(4.0 * n, n, level='full') if 'Cache locks' not in line]
        lines += [header(40.0, 8, 'full')] + [line for line in basic_report(40.0, 8, level='full') if 'Statistics' not in line]
        text, ok = analyse_lines(lines)
        self.assertTrue(ok, text)
        self.assertNotIn('guest threads waiting for the cache locks', text)
        self.assertNotIn('not in this log (level', text)

    def test_a_log_before_the_levels_keeps_the_32_line_window(self):
        # No header: the 32 lines from "Back thread:" as always; a value 31 lines after it is read, one 32 after is not.
        def old_report(t, gap):
            lines = [rep(t, 50000)]
            lines += [f'[{t:12.6f}] Service.AM <Info> x: something else {k}' for k in range(gap)]
            lines.append(f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Vulkan worker: busy 20.0% (idle 80.0%)')
            return lines
        inside = analyse_lines([line for n in range(1, 8) for line in old_report(4.0 * n, 30)])[0]
        self.assertIn('Vulkan worker busy: 20.0%', inside)
        outside = analyse_lines([line for n in range(1, 8) for line in old_report(4.0 * n, 31)])[0]
        self.assertNotIn('Vulkan worker busy', outside)
        self.assertNotIn('not in this log (level', outside)

    def test_health_absence_says_the_level(self):
        text = health(basic_report(5.0, 1))
        self.assertIn('not in this log (level basic, groups none): clipped so far', text)
        full = health([header(5.0, 1, 'full'), rep(5.0), storage_line(6.0)])
        self.assertIn('not in this log: dispatches with more than 32 storage buffers (7.9.50)', full)
        self.assertNotIn('not in this log (level', full)

    def test_absence_with_a_requested_group_does_not_claim_the_level_as_the_cause(self):
        # Stats-D1 (back-thread-split-plan.md 3.35): the level is basic but a group was asked for, and the sign is still
        # missing (an older build that does not print it): the text gives level and groups and no cause.
        lines = [header(5.0, 1, 'basic', groups='storage')] + basic_report(5.0, 1)[1:]
        text = health(lines)
        self.assertIn('not in this log (level basic, groups storage): clipped so far', text)
        self.assertNotIn('outside the level', text)
        report = analyse_lines([line for n in range(1, 8) for line in
                                [header(4.0 * n, n, 'basic', groups='storage')] + basic_report(4.0 * n, n)[1:]])[0]
        self.assertIn('PrepareCounter (occlusion segments): not in this log (level basic, groups storage; ask for level '
                      'medium)', report)

    def test_the_basic_report_of_3_38_says_which_figures_need_the_medium_level(self):
        # docs/back-thread-split-plan.md 3.38: the spans and the cache locks (with the split front's drain waits) left the
        # basic level; the figures they gave say so and name the level, the basic ones keep their value.
        lines = []
        for n in range(1, 8):
            lines += [line for line in basic_report(4.0 * n, n)
                      if 'Back thread draw spans' not in line and 'Cache locks' not in line]
        text, ok = analyse_lines(lines)
        self.assertTrue(ok, text)
        for label in ('guest threads waiting for the cache locks (OnCPUWrite, all threads)', 'query prepare span',
                      'lock wait span'):
            self.assertIn(f'{label}: not in this log (level basic, groups none; ask for level medium)', text)
        self.assertIn('front waiting for guest submissions: 0.2% of a second', text)
        # 3.39: the split front's drain waits are on the basic Split handoffs line, not on Cache locks.
        self.assertIn('front waiting on the back (split drains): 0.4% of a second', text)
        self.assertIn('Vulkan worker busy: 20.0%', text)
        # A medium report has them: no level asked; the full level says nothing about an absent figure, as before.
        medium = []
        for n in range(1, 8):
            medium += basic_report(4.0 * n, n, level='medium')
        self.assertIn('query prepare span: 2.0%', analyse_lines(medium)[0])
        self.assertNotIn('span on R', analyse_lines(medium)[0])  # the old format has no R segment: nothing said
        self.assertIn('PrepareCounter (occlusion segments): not in this log (level medium, groups none)',
                      analyse_lines(medium)[0])

    def test_the_spans_line_of_10_95_gives_e_and_r_apart(self):
        # docs/critical-path-study.md 10.95: "on E: ...; on R: ..." with the same names; E's figures as before.
        lines = []
        for n in range(1, 8):
            lines += [line.replace('(% of wall time): flush work 0.1%, query prepare 2.0%, lock wait 1.0%',
                                   '(% of wall time): on E: flush work 0.1%, query prepare 2.0%, lock wait 1.0%; '
                                   'on R: flush work 0.0%, query prepare 0.5%, lock wait 3.0%')
                      for line in basic_report(4.0 * n, n, level='medium')]
        self.assertTrue(any('; on R: ' in line for line in lines))
        text = analyse_lines(lines)[0]
        self.assertIn('query prepare span: 2.0%', text)
        self.assertIn('lock wait span: 1.0%', text)
        self.assertIn('query prepare span on R: 0.5%', text)
        self.assertIn('lock wait span on R: 3.0%', text)

    def test_the_threads_line_gives_each_group_over_the_window(self):
        # 3.38: the basic "Threads:" line, from the thread budget; a report whose reader had no data yet is left out.
        def threads(t, front, back):
            return (f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Threads: front {front:.1f}% (+10.0% spin), back '
                    f'{back:.1f}% (+5.0% spin), worker 20.0%, game 80.0%; busiest thread of each group, % of the window, '
                    'work = CPU - spin')
        lines = []
        for n in range(1, 8):
            block = basic_report(4.0 * n, n)
            block.insert(2, threads(4.0 * n, 40.0 + n, 60.0) if n != 4 else
                         f'[{4.0 * n:12.6f}] Render.Vulkan <Info> x: Report: Threads: no data yet (this window sets the '
                         'baselines)')
            lines += block
        text, ok = analyse_lines(lines)
        self.assertTrue(ok, text)
        # The window is the reports 2, 3, 5 and 6 with data (4 had none; 1 and 7 are outside the scene window).
        self.assertRegex(text, r'threads, busiest of each group, % of the window over [0-9] reports: front 4[0-9]\.[0-9]% '
                               r'\(\+10\.0% spin\), back 60\.0% \(\+5\.0% spin\), worker 20\.0%, game 80\.0%')
        self.assertIn('threads: not in this log', analyse_lines([line for n in range(1, 8)
                                                                  for line in basic_report(4.0 * n, n)])[0])

    def test_summary_says_the_level(self):
        def summary_of(lines):
            with tempfile.TemporaryDirectory() as folder:
                log = os.path.join(folder, 'run.txt')
                with open(log, 'w', encoding='utf-8') as handle:
                    handle.write('\n'.join(lines) + '\n')
                return perf_report.summary(log)
        announce = ('[   1.000000] Render.Vulkan <Info> x: BeginSession: Statistics on: EDEN_BACK_THREAD_STATS=1,storage; '
                    'level basic; groups storage; verify off')
        self.assertIn('statistics level: basic (groups none, verify off; from the report headers)',
                      summary_of([announce] + basic_report(5.0, 1)))
        self.assertIn('statistics level: basic (groups storage, verify off; announced, no report in the log)',
                      summary_of([announce]))
        self.assertIn('statistics level: not in the log (a build before the levels: every report line)',
                      summary_of([rep(5.0)]))
        self.assertIn('statistics level: statistics off', summary_of(['[   1.000000] Core <Info> x: nothing']))


def play_pair():
    """A run with a loading stretch, a played stretch with known slow frames and a menu at the end. First present at
    1.0 s. Frames: 24 x 250 ms (loading, ends at 7.0 s), then 800 x 30 ms with ten 45 ms and two 150 ms frames
    (the slow ones are far from the edges), then 10 x 200 ms (menu). Reports every 4 s: the first two are loading."""
    intervals = [250.0] * 24 + [30.0] * 800 + [200.0] * 10
    for k in range(10):
        intervals[100 + 20 * k] = 45.0
    intervals[400], intervals[500] = 150.0, 150.0
    times, ivals, _ = perf_report.read_csv_text(csv_text(intervals))
    windows = [((c - o) / 1e6, n, m) for o, c, n, m in perf_report.replay_windows(times, ivals, WINDOW_US)]
    lines = [line for line in log_lines(1.0, windows) if 'Back thread' not in line]
    return lines, intervals


def with_reports(lines, reports):
    out = lines + [rep(t, d) for t, d in reports]
    out.sort(key=lambda line: float(line[1:13]))
    return out


GOOD = [(3.5, 100), (7.5, 100)] + [(11.5 + 4 * k, 50000) for k in range(5)]  # scene 7.5..27.5 s


class PostedDraws(unittest.TestCase):
    """The draws per frame add the draws posted to the render thread to the lent ones (render_thread=on)."""

    def run_analyse(self, with_posted, lent=50000):
        lines, intervals = play_pair()
        reports = [(11.5 + 4 * k, lent) for k in range(5)]
        lines = with_reports(lines, reports)
        if with_posted:
            lines += [f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Render thread: verify off; posting (E4): draws posted '
                      f'60000/s, clears posted 5/s' for t, _ in reports]
            lines.sort(key=lambda line: float(line[1:13]))
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(lines) + '\n')
            with open(log + '.frametimes1.csv', 'w', encoding='utf-8') as handle:
                handle.write(csv_text(intervals))
            return perf_report.analyse(log, types.SimpleNamespace(start=None, end=None, threshold=40000))[0]

    def test_lent_and_posted_are_summed(self):
        text = self.run_analyse(True)
        m = re.search(r'draws per frame (\d+) \(lent (\d+) on E, posted (\d+) to the render thread', text)
        self.assertIsNotNone(m, text)
        total, lent, posted = (int(g) for g in m.groups())
        self.assertGreater(posted, 1000)
        self.assertAlmostEqual(total, lent + posted, delta=1)
        self.assertIn('draws/s on E (lent)', text)

    def test_the_scene_is_found_by_lent_plus_posted(self):
        # render_thread=on: few lent draws on E, most posted. The lent count alone is under the threshold.
        text = self.run_analyse(True, lent=600)
        self.assertNotIn('no report above', text)
        self.assertRegex(text, r'draws per frame \d+ \(lent \d+ on E, posted \d+ to the render thread')

    def test_back_time_per_draw_counts_lent_plus_posted(self):
        # busy 50.0% of a second over 600 + 60000 draws: 500000 us / 60600 = 8.25 us per draw.
        text = self.run_analyse(True, lent=600)
        m = re.search(r'back busy per draw ([\d.]+) us \(lent plus posted; includes compute, macros and waits inside the batch', text)
        self.assertIsNotNone(m, text)
        self.assertAlmostEqual(float(m[1]), 500000 / 60600, delta=0.01)
        self.assertNotIn(' us per draw', text)  # the old label read as a pure draw cost
        self.assertIn('can include preparing posted draws', text)

    def test_no_render_thread_line_keeps_the_lent_count_and_says_so(self):
        text = self.run_analyse(False)
        self.assertRegex(text, r'draws per frame \d+ \(lent on E only; posted: not in this log')
        self.assertNotIn('to the render thread', text)


class ExitCode(unittest.TestCase):
    """--summary exits non-zero whenever SELF-CHECK FAILED is printed, as the normal mode does."""

    def main_status(self, lines, intervals, extra):
        import contextlib
        import io
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(lines) + '\n')
            with open(log + '.frametimes1.csv', 'w', encoding='utf-8') as handle:
                handle.write(csv_text(intervals))
            saved, out = sys.argv, io.StringIO()
            sys.argv = ['perf_report.py', log] + extra
            try:
                with contextlib.redirect_stdout(out):
                    status = perf_report.main()
            finally:
                sys.argv = saved
        return status, out.getvalue()

    def test_summary_fails_when_the_self_check_fails(self):
        lines, intervals = reviewer_counterexample()
        for extra in (['--summary', '--from', '4', '--to', '33'], ['--from', '4', '--to', '33']):
            status, text = self.main_status(lines, intervals, extra)
            self.assertIn('SELF-CHECK FAILED', text)
            self.assertEqual(status, 1, extra)

    def test_summary_of_a_good_run_exits_zero(self):
        lines, intervals = play_pair()
        status, text = self.main_status(with_reports(lines, GOOD), intervals, ['--summary'])
        self.assertNotIn('SELF-CHECK FAILED', text)
        self.assertEqual(status, 0, text)


class GivenWindow(unittest.TestCase):
    """With --from/--to the mean, the p95 and the tail describe the same frames: the interval asked."""

    def test_the_frames_of_the_mean_are_the_frames_of_the_tail(self):
        lines, intervals = play_pair()
        lines = with_reports(lines, GOOD)
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(lines) + '\n')
            with open(log + '.frametimes1.csv', 'w', encoding='utf-8') as handle:
                handle.write(csv_text(intervals))
            # 12..26 s: the reports inside are 15.5, 19.5 and 23.5, whose own frames would be 11.5..23.5 s.
            args = types.SimpleNamespace(start=12.0, end=26.0, threshold=40000)
            text, ok = perf_report.analyse(log, args)
            tail = perf_report.tail_report(log, lines, args)
        self.assertTrue(ok, text)
        taken = int(tail.split(' frames taken')[0].split()[-1])
        self.assertIn('window 12..26 s of the log (given by --from/--to', text)
        self.assertRegex(text, rf'frames {taken - 1}: ')  # n frames give n - 1 intervals

    def test_without_from_to_the_frames_are_those_of_the_reports(self):
        lines, intervals = play_pair()
        lines = with_reports(lines, GOOD)
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(lines) + '\n')
            with open(log + '.frametimes1.csv', 'w', encoding='utf-8') as handle:
                handle.write(csv_text(intervals))
            text, _ = perf_report.analyse(log, types.SimpleNamespace(start=None, end=None, threshold=40000))
        self.assertNotIn('given by --from/--to', text)


def posted_line(t, posted):
    return (f'[{t:12.6f}] Render.Vulkan <Info> x: Report: Render thread: verify off; posting (E4): draws posted '
            f'{posted}/s, clears posted 5/s')


class AutomaticTailScene(unittest.TestCase):
    """The automatic tail finds its stretch by lent plus posted draws, and not where the main window found no scene."""

    def tail(self, lent, posted):
        lines, intervals = play_pair()
        reports = [(3.5, 100), (7.5, 100)] + [(11.5 + 4 * k, lent) for k in range(5)]
        lines = with_reports(lines, reports)
        lines += [builds_line(11.6, graphics=(2, 30.0, 20.0))]
        if posted:
            lines += [posted_line(t, 100 if k < 2 else posted) for k, (t, _) in enumerate(reports)]
        if True:
            lines.sort(key=lambda line: float(line[1:13]))
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(lines) + '\n')
            with open(log + '.frametimes1.csv', 'w', encoding='utf-8') as handle:
                handle.write(csv_text(intervals))
            args = types.SimpleNamespace(start=None, end=None, threshold=40000)
            return (perf_report.tail_report(log, lines, args),
                    '\n'.join(perf_report.shader_lines(log, lines, args)), perf_report.analyse(log, args)[0])

    def test_posted_draws_make_the_scene(self):
        # render_thread=on: 600 lent and 60000 posted a second. The lent ones alone are the load of a menu.
        tail, _, _ = self.tail(600, 60000)
        self.assertIn('1% low', tail)
        self.assertIn('automatic, 7.5..27.5 s of the log', tail)

    def test_a_run_that_never_reaches_the_threshold_has_no_scene_and_no_tail(self):
        # a game stopped at a menu: 20000 draws/s all along, the 75th-percentile rule alone would call it a stretch
        tail, shaders, analysis = self.tail(20000, 0)
        self.assertIn('no tail, no scene found: no report above 40000 draws/s', tail)
        self.assertNotIn('1% low', tail)
        self.assertIn('no played stretch: no scene found', shaders)
        self.assertIn('no report above 40000 draws/s', analysis)


class Tail(unittest.TestCase):
    def run_tail(self, lines, intervals, start=None, end=None, csv=True):
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(lines) + '\n')
            if csv:
                with open(log + '.frametimes1.csv', 'w', encoding='utf-8') as handle:
                    handle.write(csv_text(intervals))
            return perf_report.tail_report(log, lines, types.SimpleNamespace(start=start, end=end, threshold=40000))

    def test_figures_by_hand(self):
        # 200 frames: 190 of 20 ms, 8 of 50 ms, 2 of 120 ms. k = ceil(200/100) = 2, the two 120 ms frames: 8.33 FPS.
        fig = perf_report.tail_figures([20.0] * 190 + [50.0] * 8 + [120.0] * 2)
        self.assertEqual((fig['n'], fig['k']), (200, 2))
        self.assertAlmostEqual(fig['low'], 1000 * 2 / 240)
        self.assertAlmostEqual(fig['minutes'], 4440 / 60000)
        counts = {limit: count for limit, count, _ in fig['over']}
        self.assertEqual(counts, {40: 10, 50: 2, 100: 2})  # strictly above the limit: the 50 ms frames are not above 50
        self.assertAlmostEqual(fig['over'][0][2], 10 / (4440 / 60000))
        self.assertEqual(perf_report.tail_figures([30.0] * 50)['k'], 1)

    def test_scene_runs_bridge_one_low_report_but_not_two_or_a_hole(self):
        base = [(4.0 * k, 50000) for k in range(1, 20)]
        low = lambda ks: [(t, 100 if k in ks else d) for k, (t, d) in enumerate(base, 1)]
        runs, level, cut = perf_report.scene_runs(low({5}))
        self.assertEqual([len(r) for r in runs], [19])  # one low report inside: bridged, kept
        self.assertEqual((level, cut), (50000, 12500))
        runs, _, _ = perf_report.scene_runs(low({5, 6}))
        self.assertEqual([len(r) for r in runs], [4, 13])  # two in a row end the run
        runs, _, _ = perf_report.scene_runs(low({1, 19}))
        self.assertEqual([len(r) for r in runs], [17])  # low reports at the ends are not part of it
        gap = base[:8] + [(t + 20.0, d) for t, d in base[8:]]
        runs, _, _ = perf_report.scene_runs(gap)
        self.assertEqual(len(runs), 2)  # a hole of more than 10 s between reports ends the run

    def test_automatic_stretch_excludes_loading_and_the_menu_and_says_so(self):
        lines, intervals = play_pair()
        text = self.run_tail(with_reports(lines, GOOD), intervals)
        self.assertIn('automatic, 7.5..27.5 s of the log: the longest run of 5 consecutive reports', text)
        self.assertIn('draws/s >= 12500 (25% of the run\'s 75th percentile, 50000)', text)
        self.assertIn('above 40 ms 36/min (12)', text)  # the ten 45 ms and the two 150 ms frames
        self.assertIn('above 50 ms 6/min (2)', text)
        self.assertIn('above 100 ms 6/min (2)', text)
        self.assertIn('1% low 13.3 FPS (mean of the worst 7 frames)', text)  # n = 654: k = 7; 150, 150 and five 45 ms
        before = int(text.split('outside the stretch: ')[1].split(' frames before')[0])
        # the 24 loading frames end at 7.0 s, the stretch starts at 7.5: 16 played frames (7.03..7.48) are before it too
        self.assertEqual(before, 24 + 16)
        taken = int(text.split(' frames taken')[0].split()[-1])
        after = int(text.split('frames before, ')[1].split(' after')[0])
        self.assertEqual(before + taken + after, len(intervals))
        self.assertGreaterEqual(after, 10)  # the whole menu
        self.assertIn('WARNING: ' + str(taken) + ' frames, under 1000', text)

    def test_given_stretch_is_used_as_given(self):
        lines, intervals = play_pair()
        text = self.run_tail(with_reports(lines, GOOD), intervals, 7.5, 27.5)
        self.assertIn('given by --from/--to (7.5..27.5 s of the log)', text)
        self.assertNotIn('automatic', text)
        # the same stretch as the automatic one gives the same figures
        auto = self.run_tail(with_reports(lines, GOOD), intervals)
        self.assertEqual(text.split('above 40 ms')[1].split('; mean')[0], auto.split('above 40 ms')[1].split('; mean')[0])
        # a stretch that includes the loading has a different, worse tail: the loading is counted when the user says so
        loading = self.run_tail(with_reports(lines, GOOD), intervals, 1.0, 28.0)
        self.assertNotEqual(loading.split('above 40 ms')[1][:12], auto.split('above 40 ms')[1][:12])

    def test_an_unestablished_stretch_prints_no_figure(self):
        lines, intervals = play_pair()
        for reports, why in ((GOOD[:3], 'only 3 "Back thread:" reports'),
                             ([(3.5, 50000), (7.5, 50000), (11.5, 100), (15.5, 100), (19.5, 50000), (23.5, 50000), (27.5, 100), (31.5, 100), (35.5, 50000)],
                              'no run of scene reports long enough')):
            text = self.run_tail(with_reports(lines, reports), intervals)
            self.assertIn(why, text)
            self.assertNotIn('above 40 ms', text)
            self.assertNotIn('1% low', text)
        text = self.run_tail(lines, intervals)  # statistics off: no reports at all
        self.assertIn('cannot be established automatically', text)
        self.assertNotIn('1% low', text)

    def test_no_csv_or_another_runs_csv_gives_no_tail(self):
        lines, intervals = play_pair()
        self.assertIn('no frame CSV', self.run_tail(with_reports(lines, GOOD), intervals, csv=False))
        reviewer_lines, _ = reviewer_counterexample()
        text = self.run_tail(reviewer_lines, intervals, 5.0, 30.0)
        self.assertIn('no tail, SELF-CHECK FAILED', text)
        self.assertNotIn('1% low', text)

    def test_ambiguity_is_warned(self):
        lines, intervals = play_pair()
        # two low reports split a long scene into two stretches of 4 and 3 reports: the longer is taken, the other said
        reports = [(3.5, 100), (7.5, 100)] + [(11.5 + 4 * k, 50000) for k in range(4)] + [(27.5, 100), (31.5, 100)] + [(35.5 + 4 * k, 50000) for k in range(3)]
        text = self.run_tail(with_reports(lines, reports), intervals)
        self.assertIn('other scene stretches in the log (not measured): ', text)
        self.assertIn('WARNING: another stretch is at least half as long', text)



def vk_line(t, text):
    return f'[{t:12.6f}] Render.Vulkan <Info> video_core\\x.cpp:1:F: {text}'


def builds_line(t, graphics=(0, 0.0, 0.0), wait=(0, 0.0, 0.0), session=(0, 0)):
    """A Shader builds line as src/video_core/shader_build_stats.h FormatPeriodic prints it."""
    def event(name, values, stages):
        n, ms, longest = values
        text = f'{name} {n} in {ms:.1f} ms (max {longest:.1f} ms'
        return text + ('; environment 0.0, translation 0.0, SPIR-V 0.0, module 0.0, driver 0.0 ms)' if stages else ')')
    zero = (0, 0.0, 0.0)
    return vk_line(t, 'Shader builds: ' + event('graphics-sync', graphics, True) + ', ' + event('graphics-worker', zero, True)
                   + ', ' + event('compute', zero, True) + ', ' + event('new-program', zero, False)
                   + '; driver compiles outside a build: ' + event('graphics-driver', zero, False) + ', '
                   + event('compute-driver', zero, False) + '; Vulkan worker waits: ' + event('graphics-wait', wait, False)
                   + ', ' + event('compute-wait', zero, False) + f'; slow (over 50 ms) 0; slow lines this session '
                   f'{session[0]}, over the limit of 200 {session[1]}')


def slow_line(t, event, ms):
    return vk_line(t, f'[Shaders] slow: {event} {ms:.1f} ms on the back thread; programs 0000000000000abc; environment '
                      '0.0 ms, translation 0.0 ms, SPIR-V 0.0 ms, module 0.0 ms, driver 0.0 ms; slow line 1 of at most '
                      '200 this session')


def frame_end(intervals, index, first_present_s=1.0):
    """The log time of the present that ends frame `index` of play_pair."""
    return first_present_s + sum(intervals[:index + 1]) / 1000.0


class Shaders(unittest.TestCase):
    LOAD = vk_line(0.9, '[Shaders] load: 1458 records read; 1300 graphics and 150 compute pipelines built, 2 failed; '
                        'skipped 3 by an older translation, 4 by a device feature, 5 duplicate keys; 12.35 s on 15 threads')

    def run_summary(self, lines, intervals, start=None, end=None):
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(lines) + '\n')
            with open(log + '.frametimes1.csv', 'w', encoding='utf-8') as handle:
                handle.write(csv_text(intervals))
            return '\n'.join(perf_report.shader_lines(
                log, lines, types.SimpleNamespace(start=start, end=end, threshold=40000)))

    def played(self, extra):
        lines, intervals = play_pair()
        builds = [builds_line(11.6 + 4 * k, graphics=(2, 30.0, 20.0), wait=(1, 5.0, 5.0), session=(k, 0)) for k in range(5)]
        builds.insert(0, builds_line(7.6, graphics=(99, 999.0, 999.0)))  # closes the 7.5 s report: before the stretch
        # closes a report after the stretch (a menu at 43.5 s): not summed; the session's counts are its own
        builds.append(builds_line(43.6, graphics=(99, 999.0, 999.0), session=(9, 1)))
        out = with_reports(lines + builds + extra, GOOD + [(43.5, 100)])
        out.sort(key=lambda line: float(line[1:13]))
        return out, intervals

    def test_cold_with_the_versions_and_the_load_line(self):
        deleted = vk_line(0.8, '[Shaders] pipeline cache deleted: version 46 read, 47 expected; every pipeline is built '
                               'again')
        lines, intervals = self.played([vk_line(0.8, 'Deleting old pipeline cache'), deleted, self.LOAD])
        text = self.run_summary(lines, intervals)
        self.assertIn('shaders: cold: the pipeline cache was deleted (version 46 read, 47 expected)', text)
        self.assertIn('shaders load: 1458 records read; 1300 graphics', text)
        # the five lines that close the reports of the stretch (11.5..27.5 s); the ones of 7.5 s and after it left out
        self.assertIn('(5 "Shader builds" lines): graphics-sync 10 in 150.0 ms (max 20.0 ms)', text)
        self.assertIn('graphics-wait 5 in 25.0 ms (max 5.0 ms)', text)
        self.assertIn('[Shaders] slow lines in the session 9, past the limit 1', text)

    def test_warm_by_the_records_read(self):
        lines, intervals = self.played([self.LOAD])
        self.assertIn('shaders: warm: 1458 records read from the pipeline cache', self.run_summary(lines, intervals))
        empty = self.LOAD.replace('1458 records read', '0 records read')
        lines, intervals = self.played([empty])
        self.assertIn('shaders: cold: no record read', self.run_summary(lines, intervals))

    def test_a_slow_event_explains_the_frames_it_overlaps(self):
        lines, intervals = play_pair()
        first, second = frame_end(intervals, 400), frame_end(intervals, 500)
        # an 80 ms compute that ends 20 ms into the first 150 ms frame; a 400 ms wait that starts 50 ms before the end of
        # the second and is printed 350 ms after it (its line is after the frame: only its length places it); a 60 ms
        # build far from both
        lines, intervals = self.played([slow_line(first - 0.130, 'compute', 80.0),
                                        slow_line(second + 0.350, 'graphics-wait', 400.0),
                                        slow_line(second - 2.0, 'graphics-sync', 60.0)])
        text = self.run_summary(lines, intervals)
        self.assertIn('of 2 frames above 100 ms in the stretch, 2 overlap a [Shaders] slow event (by kind, a frame may '
                      'count under several: compute 1, graphics-wait 1); 0 without explanation', text)
        self.assertIn('3 slow lines in the log', text)

    def test_an_event_that_ends_before_the_frame_starts_explains_nothing(self):
        lines, intervals = play_pair()
        first = frame_end(intervals, 400)
        lines, intervals = self.played([slow_line(first - 0.151, 'compute-wait', 60.0)])
        text = self.run_summary(lines, intervals)
        self.assertIn('of 2 frames above 100 ms in the stretch, 0 overlap', text)
        self.assertIn('2 without explanation', text)

    def test_an_old_log_says_not_in_this_log_and_still_tells_a_cold_run(self):
        lines, intervals = play_pair()
        lines = with_reports(lines + [vk_line(0.8, 'Deleting old pipeline cache')], GOOD)
        text = self.run_summary(lines, intervals)
        self.assertIn('shaders: cold: the pipeline cache was deleted ("Deleting old pipeline cache"; the versions are not '
                      'in this log)', text)
        self.assertIn('shaders load: not in this log', text)
        self.assertIn('shaders builds: not in this log', text)
        self.assertIn('shaders attribution: no Shader builds line', text)
        self.assertNotIn(' 0 overlap', text)
        warm = with_reports(play_pair()[0] + [vk_line(0.8, 'Pipeline cache read 1458 entries (123 bytes)')], GOOD)
        self.assertIn('shaders: warm: 1458 records read', self.run_summary(warm, intervals))
        self.assertIn('cold or warm not in this log', self.run_summary(with_reports(play_pair()[0], GOOD), intervals))

    def test_a_report_below_the_level_of_the_line_names_the_level(self):
        # The Shader builds line prints from level medium or with the group shaders (back_thread_split_plan 3.29): a
        # basic report without it names the level and the groups, as every other absent figure, not an old build.
        lines, intervals = play_pair()
        reports = with_reports(lines, GOOD)
        first = next(i for i, line in enumerate(reports) if perf_report.REPORT.match(line))
        reports.insert(first, header(0.5, 1, 'basic'))
        text = self.run_summary(reports, intervals)
        self.assertIn('shaders builds: not in this log (level basic, groups none)', text)
        self.assertIn('no [Shaders] slow line either: not in this log (level basic, groups none)', text)

    def test_statistics_off_is_said(self):
        lines, intervals = play_pair()
        text = self.run_summary(lines + [self.LOAD], intervals)
        self.assertIn('shaders load: 1458 records read', text)  # printed with the statistics off too
        self.assertIn('shaders builds: statistics off', text)



class SceneWindow(unittest.TestCase):
    """The reports the figures come from: the end of the scene, not its start (a game settles after the save loads)."""

    @staticmethod
    def reports(draws):
        return [(4.0 * (k + 1), value, 50.0, 0.0, k) for k, value in enumerate(draws)]

    def test_the_last_five_of_the_scene_without_its_very_last_report(self):
        reports = self.reports([100, 200, 50000, 60000, 61000, 62000, 63000, 64000, 65000, 66000, 67000])
        window = perf_report.scene_window(reports, 2, 40000, False)
        self.assertEqual([r[1] for r in window], [62000, 63000, 64000, 65000, 66000])

    def test_early_is_the_rule_of_before(self):
        reports = self.reports([100, 200, 50000, 60000, 61000, 62000, 63000, 64000, 65000, 66000, 67000])
        window = perf_report.scene_window(reports, 2, 40000, True)
        self.assertEqual([r[1] for r in window], [60000, 61000, 62000, 63000, 64000])

    def test_a_load_in_the_middle_starts_the_run_again_and_the_menu_is_left_out(self):
        # scene, a load below the threshold, the scene again, then the menu
        reports = self.reports([50000, 60000, 61000, 300, 62000, 63000, 64000, 65000, 66000, 67000, 68000, 500])
        window = perf_report.scene_window(reports, 0, 40000, False)
        self.assertEqual([r[1] for r in window], [63000, 64000, 65000, 66000, 67000])

    def test_a_short_run_after_a_load_is_not_filled_up_from_before_the_load(self):
        reports = self.reports([50000, 60000, 61000, 62000, 63000, 300, 64000, 65000, 66000, 500])
        window = perf_report.scene_window(reports, 0, 40000, False)
        self.assertEqual([r[1] for r in window], [64000, 65000, 66000])

    def test_a_short_scene_keeps_every_report_after_the_first(self):
        reports = self.reports([100, 50000, 60000, 61000, 62000])
        window = perf_report.scene_window(reports, 1, 40000, False)
        self.assertEqual([r[1] for r in window], [60000, 61000, 62000])

class Settling(unittest.TestCase):
    """The WARNING when the window's first and last report differ in back time per draw (busy 50% fixed, so the time per
    draw is 5e5 / draws/s)."""

    @staticmethod
    def text(window_draws):
        # the scene start (holds the load), the window of five, the very last report (left out)
        draws = [50000, 50000, 50000] + window_draws + [50000]
        text, _ = analyse_lines([rep(4.0 * (k + 1), d) for k, d in enumerate(draws)])
        return text

    def test_warns_when_the_time_per_draw_moves_more_than_five_percent(self):
        # 10.00 -> 12.50 us per draw (+22%) and the other way round (-18%)
        self.assertIn('WARNING: the window is still settling', self.text([50000, 50000, 50000, 50000, 41000]))
        self.assertIn('WARNING: the window is still settling', self.text([41000, 50000, 50000, 50000, 50000]))

    def test_no_warning_when_it_moves_less(self):
        # 10.00 -> 10.20 us per draw (+2%)
        self.assertNotIn('still settling', self.text([50000, 50000, 50000, 50000, 49000]))
        self.assertNotIn('still settling', self.text([50000] * 5))

    def test_the_limit_is_five_percent(self):
        # +4% (draws 50000 -> 48080 gives 10.00 -> 10.4 us, drift 4%) stays quiet; +8% warns
        self.assertNotIn('still settling', self.text([50000, 50000, 50000, 50000, 48080]))
        self.assertIn('still settling', self.text([50000, 50000, 50000, 50000, 46300]))


def site_line(t, function, text='x', source='video_core\\some_cache.h'):
    return f'[{t:12.6f}] HW.GPU <Info> {source}:{100 + int(t) % 7}:{function}: {text}'


class LogVolume(unittest.TestCase):
    BOOT = '[   10.000000] Frontend <Info> yuzu\\main_window.cpp:2579:BootGame: Booting game: 0100000000000000 | Game | '

    def session(self, extra=(), end=310.0):
        """A session of 300 s from the boot: the options at the start, one line per shader over 5 s, a budgeted line
        (twice in the second half: the gaps double), five lines in the last second, and a closing line at the end."""
        lines = [self.BOOT]
        lines += [site_line(10.5, 'LogSettings', f'option {index}', 'common\\settings.cpp') for index in range(40)]
        lines += [site_line(11.0 + index * 0.25, 'LoadShader', f'program {index}') for index in range(20)]
        lines += [site_line(t, 'Budgeted') for t in (12.0, 13.0, 15.0, 19.0, 27.0, 43.0, 75.0, 139.0, 170.5, 267.0)]
        lines += [site_line(end - 0.5, 'ReportHealth') for _ in range(5)]
        lines += list(extra)
        lines.append(site_line(end, 'End'))
        return sorted(lines, key=lambda line: float(line[1:13]))

    def volume(self, lines):
        return '\n'.join(perf_report.volume_lines(lines))

    def test_a_periodic_site_is_named_and_the_bounded_ones_are_not(self):
        periodic = [site_line(20.0 + 10 * index, 'LogPool', source='video_core\\renderer_vulkan\\vk_pool.h')
                    for index in range(29)]
        fewer = [site_line(25.0 + 20 * index, 'LogOther') for index in range(14)]
        text = self.volume(self.session(fewer + periodic))
        self.assertIn('log volume: 120 lines', text)
        self.assertIn('in 5.0 min since the last game booted', text)
        self.assertIn('WARNING: 2 site(s) keep printing with the statistics off, 43 lines (36%): vk_pool.h LogPool 29, '
                      'some_cache.h LogOther 14 (', text)
        for bounded in ('LogSettings', 'LoadShader', 'Budgeted', 'ReportHealth'):
            self.assertNotIn(bounded, text)

    def test_three_distinct_seconds_of_the_second_half_is_the_line(self):
        def late(times):
            return self.volume(self.session([site_line(t, 'Late') for t in times]))
        self.assertIn('some_cache.h Late 3', late((200.0, 230.0, 260.0)))
        self.assertNotIn('WARNING', late((200.0, 230.0)))
        # the same second is one moment, and the first half does not count
        self.assertNotIn('WARNING', late((200.1, 200.2, 200.3, 230.0)))
        self.assertNotIn('WARNING', late((100.0, 120.0, 140.0, 200.0, 230.0)))

    def test_a_clean_session_says_so(self):
        text = self.volume(self.session())
        self.assertIn('statistics off and no other site keeps printing through the session', text)
        self.assertNotIn('WARNING', text)

    def test_a_line_the_user_turned_on_is_said_and_not_warned_of(self):
        overlay = [site_line(20.0 + 10 * index, 'updateStats', source='yuzu\\render\\performance_overlay.cpp')
                   for index in range(29)]
        text = self.volume(self.session(overlay))
        self.assertIn('periodic by choice: performance_overlay.cpp updateStats 29 (the performance overlay is on); '
                      'statistics off and no other site keeps printing', text)
        self.assertNotIn('WARNING', text)
        periodic = [site_line(21.0 + 10 * index, 'LogPool') for index in range(29)]
        text = self.volume(self.session(overlay + periodic))
        self.assertIn('periodic by choice: performance_overlay.cpp updateStats 29', text)
        self.assertIn('WARNING: 1 site(s) keep printing with the statistics off, 29 lines (21%): some_cache.h LogPool 29 (',
                      text)

    def test_statistics_on_or_a_short_session_is_not_judged(self):
        periodic = [site_line(20.0 + 10 * index, 'LogPool') for index in range(29)]
        text = self.volume(self.session(periodic + [rep(100.0)]))
        self.assertIn('statistics on: repeating lines not judged', text)
        self.assertNotIn('WARNING', text)
        short = [self.BOOT] + [site_line(11.0 + index, 'LogPool') for index in range(40)]
        text = self.volume(short)
        self.assertIn('in 0.7 min since the last game booted; under 60 s: repeating lines not judged', text)
        self.assertNotIn('WARNING', text)

    def test_only_the_last_game_counts(self):
        before = [site_line(float(t), 'OldGame') for t in range(1, 10)]
        text = self.volume(before + self.session())
        self.assertIn('log volume: 77 lines', text)
        self.assertNotIn('WARNING', text)
        menu = [site_line(float(t), 'Menu') for t in range(0, 200, 5)]
        text = self.volume(menu)
        self.assertIn('of a log with no game booted', text)
        self.assertIn('some_cache.h Menu 40', text)
        self.assertIn('no line with a source site', self.volume(['not a log line']))

    def test_more_sites_than_named(self):
        extra = [site_line(20.0 + 10 * index + number / 100, f'Site{number}') for index in range(29)
                 for number in range(10)]
        text = self.volume(self.session(extra))
        self.assertIn('WARNING: 10 site(s) keep printing', text)
        self.assertIn('some_cache.h Site7 29 and 2 more (', text)

    def test_the_summary_has_the_line(self):
        with tempfile.TemporaryDirectory() as folder:
            log = os.path.join(folder, 'run.txt')
            with open(log, 'w', encoding='utf-8') as handle:
                handle.write('\n'.join(self.session()) + '\n')
            text = perf_report.summary(log)
        self.assertIn('   log volume: 77 lines', text)
        self.assertLess(text.index('   health session'), text.index('   log volume:'))


if __name__ == '__main__':
    unittest.main()
