#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""One table per run from a log of EDEN_BACK_THREAD_STATS=1 and its frame CSV (AGENTS.md 7, docs/perf-ledger.md).

The window is the last five 4 s reports of the scene (the run above --threshold draws/s, without its very last report;
--early: the five right after the scene start, the rule before 2026-11-17), or --from/--to in
log seconds for a scene that never crosses it. Everything is read from the log and the CSV; nothing is estimated.
Per-frame figures divide a per-second counter by the frames the CSV has in the window, so a cost outside the back
thread shows up even when the time per draw does not move.

--summary also prints the health signs (HEALTH, a table: adding a sign is one entry) and the emulator's own [Health]
block of the session when the log has it (R5), then the shaders block (docs/speed-round.md V4.3: cold or warm run, the
load, the builds of the played stretch and which of its frames above 100 ms a [Shaders] slow line overlaps). Every run ends with the tail of the played stretch (frames above 40, 50 and 100 ms per minute and the 1% low, AGENTS.md 7 metric 0), over --from/--to or over
an automatic stretch (see tail_report) that is printed with the figures; when it cannot be established nothing is printed.

The report block of a run is read from its header line ("Statistics report #N: ...; level L; groups G", since the levels of
docs/back-thread-split-plan.md 3.29) to the next one; a log without the header (every build before the levels) is read as
before, 32 lines from "Back thread:". A figure that is absent while the level is below full says "not in this log (level L, groups G)": the level and the
groups are read from the log, the script keeps no table of which line belongs to which level or group, so it does not
claim the cause (a build without the line looks the same).

Usage: perf_report.py LOG[.gz] [LOG ...] [--threshold 40000] [--early] [--from S --to S] [--summary]
The CSV is LOG + '.frametimes1.csv' (strip '.gz' first). Exit code 1 when a self-check fails.
"""
import argparse
import gzip
import math
import re
import statistics
import sys
from typing import NamedTuple, Optional

REPORT = re.compile(r'\[\s*([\d.]+)\].*Back thread: (\d+) draws/s; busy ([\d.]+)%.*other busy[^0-9]*([\d.]+)%')
# The first line of every report since the levels (back_thread_stats.cpp, Report) and the line BeginSession writes at the
# start of a game with the statistics on.
POSTED = re.compile(r'posting \(E4\): draws posted (\d+)/s')  # Render thread line: draws posted to the render thread
REPORT_HEADER = re.compile(r'Statistics report #\d+: window [\d.]+ s; level (\w+); groups (\S+)')
SELECTION_LINE = re.compile(r'Statistics on: EDEN_BACK_THREAD_STATS=(.*); level (\w+); groups (\S+); verify (\w+)')
FULL_LEVEL = 'full'
# Without a header, the block of a report is the 32 lines from "Back thread:" on (a build before the levels).
OLD_BLOCK_LINES = 32
# Counters summed over the window, as (label, pattern with one group of microseconds per second, the level of the line
# that prints it). The level is said when the figure is absent from a report below it (docs/back-thread-split-plan.md
# 3.38: the spans and the cache locks moved to the medium level; the split front's drain waits, once on the cache locks
# line, are on the basic "Split handoffs" line since 3.39).
LEVELS = {'basic': 1, 'medium': 2, 'full': 3}
PER_SECOND_US = [
    # On the basic "Split handoffs" line since 3.39 (on "Cache locks" before: an older log still matches).
    ('front waiting on the back (split drains)', r'Split front: \d+ drains/s waiting (\d+) us/s', 'basic'),
    ('front waiting for guest submissions', r'front waiting for guest submissions \d+ times/s, (\d+) us/s', 'basic'),
    ('guest threads waiting for the cache locks (OnCPUWrite, all threads)', r'OnCPUWrite \d+/s waiting (\d+) us/s',
     'medium'),
    ('other threads in Wait(tick)', r'Wait\(tick\) on other threads [\d.]+/s (\d+) us/s', 'basic'),
    ('PrepareCounter (occlusion segments)', r'PrepareCounter (\d+) us/s', 'medium'),
]
# The spans line: one list of buckets before docs/critical-path-study.md 10.95, then "on E: ...; on R: ..." with the same
# names. The first match of a bucket is E's in both formats.
PERCENT = [
    ('query prepare span', r'query prepare ([\d.]+)%', 'medium'),
    ('lock wait span', r'lock wait ([\d.]+)%', 'medium'),
    ('Vulkan worker busy', r'Vulkan worker: busy ([\d.]+)%', 'basic'),
]
# 10.95: R's half of the posted draws; only in a log of the new format (absent in an older one, so nothing is said).
PERCENT_ON_R = [
    ('query prepare span on R', r'; on R: .*?query prepare ([\d.]+)%'),
    ('lock wait span on R', r'; on R: .*?lock wait ([\d.]+)%'),
]
# The "Threads:" line (basic level since 3.38, from the thread budget): the busiest thread of each group, its work and,
# for the GPU threads, its spin, in % of the report's window.
THREADS = re.compile(r'Threads: (.*?); busiest thread of each group')
THREAD_ITEM = re.compile(r'(\w+) ([\d.]+)%(?: \(\+([\d.]+)% spin\))?')


# The "Video memory" line (basic level, back_thread_stats.cpp): the device's usage and budget (or "not available"), the
# texture cache's own accounting and the images of the report's window; since docs/gpu-contract-inventory.md 7.10.37 also
# the deletions of the superseded target sweep (absent in older logs).
VIDEO_MEMORY = re.compile(r'Video memory: device (?:used (\d+) of (\d+) MiB|not available); texture cache (\d+) MiB '
                          r'\(collector expected (\d+), critical (\d+) MiB\); images created ([\d.]+)/s, deleted ([\d.]+)/s '
                          r'\(by the collector ([\d.]+)/s(?:, by the superseded target sweep ([\d.]+)/s, ([\d.]+) MiB/s)?\)')


def video_memory_lines(blocks):
    """The video memory of the window from the "Video memory" line of each report: the device's usage (mean over the
    reports, and the first to the last, so a run that is filling up shows), the texture cache's, and the images per
    second. A log of a build before the line says "not in this log"; a device that never answered says so."""
    found = [m for block in blocks for line in block if (m := VIDEO_MEMORY.search(line))]
    if not found:
        return ['   video memory: not in this log (a build before the Video memory line)']
    device = [(int(m[1]), int(m[2])) for m in found if m[1] is not None]
    cache = [int(m[3]) for m in found]
    out = []
    if device:
        used = [u for u, _ in device]
        out.append(f'   video memory, device used: mean {statistics.mean(used):.0f} MiB of {device[-1][1]} MiB, first {used[0]} -> '
                   f'last {used[-1]} MiB over {len(device)} reports')
    else:
        out.append('   video memory, device used: not available (not Vulkan, or no VK_EXT_memory_budget)')
    out.append(f'   video memory, texture cache: mean {statistics.mean(cache):.0f} MiB, first {cache[0]} -> last {cache[-1]} MiB '
               f'(collector expected {found[-1][4]}, critical {found[-1][5]} MiB)')
    out.append(f'   video memory, images per second: created {statistics.mean(float(m[6]) for m in found):.0f}, deleted '
               f'{statistics.mean(float(m[7]) for m in found):.0f}, of which by the collector '
               f'{statistics.mean(float(m[8]) for m in found):.0f}')
    swept = [m for m in found if m[9] is not None]
    if swept:
        out.append(f'   video memory, superseded target sweep: deleted {statistics.mean(float(m[9]) for m in swept):.1f}/s, '
                   f'{statistics.mean(float(m[10]) for m in swept):.1f} MiB/s over {len(swept)} reports')
    return out


def threads_lines(blocks, fps):
    """The "Threads:" line of each report of the window (docs/back-thread-split-plan.md 3.38): the mean over the reports of
    each group's busiest thread, work and spin in % of a report's window, and in ms of work per frame when the CSV gives
    the frame rate. A log without the line says so; a report whose reader had no data yet is left out."""
    rows = {}
    seen = 0
    for block in blocks:
        for line in block:
            if (m := THREADS.search(line)):
                seen += 1
                for name, work, spin in THREAD_ITEM.findall(m[1]):
                    entry = rows.setdefault(name, ([], []))
                    entry[0].append(float(work))
                    if spin:
                        entry[1].append(float(spin))
                break
    if not seen:
        return ['   threads: not in this log (a build before the Threads line, or no report with data yet)']
    cells = []
    for name, (works, spins) in rows.items():
        cell = f'{name} {statistics.mean(works):.1f}%'
        if spins:
            cell += f' (+{statistics.mean(spins):.1f}% spin)'
        if fps:
            cell += f' = {statistics.mean(works) * 10.0 / fps:.1f} ms of work per frame'
        cells.append(cell)
    return [f'   threads, busiest of each group, % of the window over {seen} reports: ' + ', '.join(cells)]


def read_lines(path):
    opener = gzip.open if path.endswith('.gz') else open
    with opener(path, 'rt', encoding='utf-8', errors='replace') as handle:
        return handle.read().splitlines()


def report_headers(lines):
    """(line index, level, groups) of every report header in the log, in order; empty for a log before the levels."""
    return [(index, m[1], m[2]) for index, line in enumerate(lines) if (m := REPORT_HEADER.search(line))]


def report_block(lines, headers, index):
    """The lines of the report whose "Back thread:" line is lines[index], its level and its groups (None before the
    levels). With
    headers: from the last header at or before the line to the next header (or the end of the log). Without: the 32
    lines from the "Back thread:" line, as always."""
    before = [h for h in headers if h[0] <= index]
    if not before:
        return lines[index:index + OLD_BLOCK_LINES], None, None
    start, level, groups = before[-1]
    after = [h[0] for h in headers if h[0] > start]
    return lines[start:after[0] if after else len(lines)], level, groups


def level_text(levels):
    """The level(s) of some reports as one name ('basic', or 'basic/full' when they differ)."""
    return '/'.join(sorted(set(levels)))


def absence_text(levels, groups, needed=None):
    """What an absent figure says: nothing at level full (or before the levels), else the level and the groups read from
    the log, without naming a cause: "not in this log (level basic, groups none)". `needed`: the level of the line that
    prints the figure, when the caller knows it; a report below it adds "; ask for level <needed>" (3.38)."""
    if not below_full(levels):
        return ''
    ask = ''
    if needed is not None and any(level is not None and LEVELS.get(level, 3) < LEVELS[needed] for level in levels):
        ask = f'; ask for level {needed}'
    return f' (level {level_text(levels)}, groups {"/".join(sorted({g for g in groups if g is not None})) or "?"}{ask})'


def below_full(levels):
    """Whether a level of these reports leaves lines out (None is a report before the levels: every line)."""
    return any(level is not None and level != FULL_LEVEL for level in levels)


SETTING = re.compile(r'LogSettings: ([M-])([C-]) (\w+)\.(\w+): (.*)$')
# Always shown, changed or not: they decide which path the emulator takes for the things these reports measure
# (docs/gpu-contract-inventory.md 7.10.24: one of them cost two days while it sat unseen in the menu).
WATCHED = ('vram_usage_mode', 'astc_recompression', 'accelerate_astc', 'force_max_clock', 'use_asynchronous_shaders',
           'gpu_accuracy', 'resolution_setup', 'use_disk_shader_cache')
# Changed from the default but of no interest to a measurement.
QUIET = ('log_filter', 'flush_line', 'volume', 'network_interface', 'serial_battery', 'serial_unit', 'rng_seed',
         'custom_rtc_offset', 'language_index', 'region_index', 'time_zone_index')


def settings_lines(lines):
    """The options of the run, from the configuration the emulator logs when a game starts. The last print wins
    (the per-game configuration is applied after the global one)."""
    seen = {}
    for line in lines:
        if m := SETTING.search(line):
            seen[m[4]] = (m[1] == 'M', m[2] == 'C', m[3], m[5].strip())
    if not seen:
        return ['   settings: the log has no configuration lines']
    watched = ', '.join(f'{key}={seen[key][3]}' + ('' if not seen[key][0] else '*') for key in WATCHED if key in seen)
    changed = ', '.join(f'{value[2]}.{key}={value[3]}' + (' (per game)' if value[1] else '')
                        for key, value in sorted(seen.items())
                        if value[0] and key not in WATCHED and key not in QUIET)
    return [f'   settings watched (* = not the default): {watched}',
            f'   other settings not at their default: {changed or "none"}']


FRAME_WINDOW = re.compile(r'^\[ *([\d.]+)\].*\[FrameStats\] #\d+[^:]*: (\d+) intervalos, ([\d.]+) FPS')
# The session's window, from the line FrameStats prints when it starts (the Debug option; 4 s by default, 5 s before it).
FRAME_WINDOW_SIZE = re.compile(r'\[FrameStats\] ligado: .*janela (\d+) s')
# Lines that mean a run should not be read as a clean measurement, counted for the summary.
SIGNS = (('alarms of the contained-image discard', '[ContainedImages] alarm'),
         ('native draws that failed', 'Native graphics draw failed'),
         ('shader programs refused', 'program refused'),
         ('native shaders rejected', 'shader rejected'),
         ('userspace panics', 'Userspace PANIC'),
         ('unmapped device reads', 'Unmapped Device ReadBlock'))


def summary(path):
    """What a run was, whatever the game and whether or not it has the statistics: the options, the signs of
    trouble and the frame rate of each FrameStats window (its size is the session's). For the end of a run on the user's
    machine."""
    lines = read_lines(path)
    out = [f'== {path}'] + settings_lines(lines)
    counts = [(label, sum(1 for line in lines if needle in line)) for label, needle in SIGNS]
    out.append('   signs: ' + (', '.join(f'{n} {label}' for label, n in counts if n) or 'none of the ones counted'))
    out.append(statistics_level_line(lines))
    out += health_lines(lines)
    out += volume_lines(lines)
    windows = [(float(m[1]), int(m[2]), float(m[3])) for line in lines if (m := FRAME_WINDOW.match(line))]
    if windows:
        sizes = {m[1] for line in lines if (m := FRAME_WINDOW_SIZE.search(line))}
        size = f'{sizes.pop()} s' if len(sizes) == 1 else ('size not in the log' if not sizes else 'sizes ' + '/'.join(sorted(sizes)) + ' s')
        out.append(f'   FPS by window ({size}; time in the log): '
                   + ' '.join(f'{t:.0f}s:{fps:.0f}' for t, _, fps in windows))
    else:
        out.append('   no [FrameStats] window: the run had no frame statistics (profile without EDEN_BACK_THREAD_STATS?)')
    return '\n'.join(out)


# The default log does not grow with the time played (the user's rule, 2026-12-09). With the statistics off, a line
# that keeps coming is a periodic counter that belongs behind the statistics, or an event that belongs under a
# Common::LogBudget (the first ones, then the powers of two). A site is a source file and a function.
LOG_SITE = re.compile(r'^\[ *([\d.]+)\] \S+ <\w+> (\S+?):\d+:([^:]+): ')
BOOT_LINE = 'Booting game: '
VOLUME_MIN_SECONDS = 60.0  # a shorter session has no second half worth judging
VOLUME_LATE_SECONDS = 3    # distinct seconds of the second half with a line of the site
VOLUME_NAMED = 8
# Periodic by a setting the user turned on, not by default: said, not warned of.
VOLUME_CHOSEN = {'performance_overlay.cpp updateStats': 'the performance overlay is on'}


def volume_lines(lines):
    """--summary: the size of the log since the last game booted and, with the statistics off, the sites that keep
    printing through the session: those with lines in 3 or more distinct seconds of its second half. A line under the
    log budget doubles its gap, so at a steady rate it lands there once or twice; a burst at the start (the options,
    one line per shader) is not in that half and one at the end is a single second."""
    booted, rows = False, []
    for line in lines:
        if not (m := LOG_SITE.match(line)):
            continue
        if BOOT_LINE in line:
            booted, rows = True, []
        rows.append((float(m[1]), m[2].replace('\\', '/').rsplit('/', 1)[-1] + ' ' + m[3].strip(), len(line) + 1))
    if not rows:
        return ['   log volume: no line with a source site in the log']
    first, seconds = rows[0][0], rows[-1][0] - rows[0][0]
    head = (f'   log volume: {len(rows)} lines, {sum(row[2] for row in rows) / 1024:.0f} KiB in {seconds / 60:.1f} min '
            + ('since the last game booted' if booted else 'of a log with no game booted'))
    if any(REPORT.match(line) or REPORT_HEADER.search(line) or SELECTION_LINE.search(line) for line in lines):
        return [head + '; statistics on: repeating lines not judged (the report is periodic)']
    if seconds < VOLUME_MIN_SECONDS:
        return [head + f'; under {VOLUME_MIN_SECONDS:.0f} s: repeating lines not judged']
    middle = first + seconds / 2
    counts, late = {}, {}
    for t, site, _ in rows:
        counts[site] = counts.get(site, 0) + 1
        if t > middle:
            late.setdefault(site, set()).add(int(t))
    repeating = sorted((site for site, moments in late.items() if len(moments) >= VOLUME_LATE_SECONDS),
                       key=lambda site: (-counts[site], site))
    chosen = [site for site in repeating if site in VOLUME_CHOSEN]
    repeating = [site for site in repeating if site not in VOLUME_CHOSEN]
    if chosen:
        head += '; periodic by choice: ' + ', '.join(f'{site} {counts[site]} ({VOLUME_CHOSEN[site]})' for site in chosen)
    if not repeating:
        return [head + '; statistics off and no other site keeps printing through the session']
    total = sum(counts[site] for site in repeating)
    named = ', '.join(f'{site} {counts[site]}' for site in repeating[:VOLUME_NAMED])
    more = f' and {len(repeating) - VOLUME_NAMED} more' if len(repeating) > VOLUME_NAMED else ''
    return [head, f'   log volume WARNING: {len(repeating)} site(s) keep printing with the statistics off, {total} lines '
                  f'({100 * total / len(rows):.0f}%): {named}{more} (a periodic line belongs behind the statistics, a '
                  'repeating event under a log budget)']


def statistics_level_line(lines):
    """The level of the statistics of the run, from the report headers (or the line of BeginSession), for --summary."""
    headers = report_headers(lines)
    announced = [m for line in lines if (m := SELECTION_LINE.search(line))]
    if headers:
        levels = level_text(h[1] for h in headers)
        groups = '/'.join(sorted({h[2] for h in headers}))
        verify = f', verify {announced[-1][4]}' if announced else ''
        return f'   statistics level: {levels} (groups {groups}{verify}; from the report headers)'
    if announced:
        m = announced[-1]
        return f'   statistics level: {m[2]} (groups {m[3]}, verify {m[4]}; announced, no report in the log)'
    if any(REPORT.match(line) for line in lines):
        return '   statistics level: not in the log (a build before the levels: every report line)'
    return '   statistics level: statistics off (no report in the log)'


class Sign(NamedTuple):
    """One health sign. kind: count (lines that match; `total` is a pattern for the emulator's own running total on
    the line, for warnings that are budgeted), last (final value of a "so far" counter), sum (of the logged lines),
    max / range (of a per-second value over the reports; range is over the reports where it is not zero), distinct
    (set of captures). `stats` marks a sign that lives in a per-second report: absent when the statistics are off,
    and "not in this log" when they are on but this build did not print it (absent is not zero)."""
    group: str
    label: str
    pattern: str
    kind: str
    stats: bool = False
    total: Optional[str] = None


def _wo(which, position):
    """Work outcomes: one reason of the rejected draws or dispatches (the line is `draws ... rejected (no pipeline
    A/s, configure B/s, exception C/s); dispatches ... rejected (no pipeline A/s, configure B/s, grid limit C/s,
    exception D/s)`)."""
    draws = ['no pipeline', 'configure', 'exception']
    dispatches = ['no pipeline', 'configure', 'grid limit', 'exception']
    names = draws if which == 'draws' else dispatches
    parts = [r'(\d+)' if k == position else r'\d+' for k in range(len(names))]
    body = ', '.join(f'{name} {part}/s' for name, part in zip(names, parts))
    if which == 'draws':
        return rf'Work outcomes: draws recorded .*?rejected \({body}\); dispatches'
    return rf'Work outcomes: .*?dispatches recorded \d+/s, rejected \({body}\)'


def _nullso(reason):
    return rf'null so far: .*?\b{reason} (\d+)'


# The first name in the pattern text is what the log prints (src/video_core/shader_cache.cpp, back_thread_stats.cpp,
# texture_cache.h, shader_environment.cpp, pipeline_helper.h); a wording change there turns a sign into "not in this log".
HEALTH = (
    Sign('shaders', 'programs with untracked global accesses', r'failed to track for \d+ global accesses of program ([0-9a-f]+)', 'distinct'),
    Sign('shaders', 'programs counted by the emulator ("in this game", budgeted lines)', r'failed to track for .*programs in this game: (\d+)', 'last'),
    Sign('shaders', 'pointer array slots or table entries left out at the storage buffer limit', r'(\d+) pointer array slots or table entries left out at the storage buffer limit', 'sum'),
    Sign('shaders', 'dynamic pointer leaves without a descriptor', r'(\d+) dynamic pointer leaves without a descriptor', 'sum'),
    Sign('shaders', 'draws rejected, no pipeline', _wo('draws', 0), 'max', True),
    Sign('shaders', 'draws rejected, configure', _wo('draws', 1), 'max', True),
    Sign('shaders', 'draws rejected, exception', _wo('draws', 2), 'max', True),
    Sign('shaders', 'dispatches rejected, no pipeline', _wo('dispatches', 0), 'max', True),
    Sign('shaders', 'dispatches rejected, configure', _wo('dispatches', 1), 'max', True),
    Sign('shaders', 'dispatches rejected, grid limit', _wo('dispatches', 2), 'max', True),
    Sign('shaders', 'dispatches rejected, exception', _wo('dispatches', 3), 'max', True),
    Sign('shaders', 'Software HMMA requires', r'Software HMMA requires', 'count'),
    Sign('shaders', 'Lane operation without subgroup operations', r'Lane operation in a \w+ program', 'count'),
    Sign('shaders', 'Storage buffer limit', r'Storage buffer limit', 'count'),
    Sign('shaders', 'form-bit warnings (programs)', r'the form check flags as their form', 'count', False,
         r'programs with such instructions in this game: (\d+)'),
    Sign('storage', 'clipped so far', r'Native storage bindings .*?clipped so far (\d+)', 'last', True),
    Sign('storage', 'null, unmapped', _nullso('unmapped'), 'last', True),
    Sign('storage', 'null, no contiguous run', _nullso('no contiguous run'), 'last', True),
    Sign('storage', 'null, empty range', _nullso('empty range'), 'last', True),
    Sign('storage', 'null, table holder null', _nullso('table holder null'), 'last', True),
    Sign('storage', 'null, table entry unmapped', _nullso('table entry unmapped'), 'last', True),
    Sign('storage', 'null, table entry null', _nullso('table entry null'), 'last', True),
    Sign('storage', 'null, slot unmapped (7.9.59)', _nullso('slot unmapped'), 'last', True),
    Sign('storage', 'table entries (7.9.42)', r'table entries \(7\.9\.42\) (\d+)/s', 'range', True),
    Sign('storage', 'table entries in GPU-written memory', r'of them in GPU-written memory (\d+)/s', 'range', True),
    Sign('storage', 'dispatches with more than 32 storage buffers (7.9.50)', r'dispatches with more than 32 storage buffers \(7\.9\.50\) (\d+)/s', 'range', True),
    Sign('storage', 'their storage bindings (7.9.50)', r'their storage bindings (\d+)/s', 'range', True),
    Sign('storage', 'of them null (7.9.50)', r'of them null (\d+)/s', 'range', True),
    Sign('storage', 'uniform bindings unmapped (bound as null)', r'uniform bindings unmapped \(bound as null\) so far (\d+)', 'last', True),
    Sign('storage', 'memo mismatches, native storage', r'memo mismatches so far .*?native storage (\d+)', 'last', True),
    Sign('storage', 'memo mismatches, storage resolution', r'memo mismatches so far .*?storage resolution (\d+)', 'last', True),
    Sign('storage', 'memo mismatches, uniform', r'memo mismatches so far .*?uniform (\d+)\s*$', 'last', True),
    Sign('textures', 'null view, integer format', r'null views of buffer-backed records \(S13\.47\): integer format (\d+)/s', 'max', True),
    Sign('textures', 'null view, no view of the type', r'no view of the type (\d+)/s', 'max', True),
    Sign('textures', 'null view, aspect is not depth', r'aspect is not depth (\d+)/s', 'max', True),
    Sign('textures', 'null view, no depth comparison', r'no depth comparison (\d+)/s', 'max', True),
    Sign('textures', 'null table elements, outside the buffer', r'null table elements decoded \(S13d\): outside the buffer (\d+)/s', 'max', True),
    Sign('textures', 'null table elements, excluded by tag', r'excluded by tag (\d+)/s', 'max', True),
    Sign('textures', 'null table elements, handle past the TIC or TSC table', r'handle past the TIC or TSC table (\d+)/s', 'max', True),
    Sign('textures', 'image view index past the pool', r'image view index \S+ is past the pool', 'count', False,
         r'is past the pool \(limit \S+, \w+, total (\d+)\)'),
    Sign('textures', 'sampler index past the pool', r'sampler index \S+ is past the pool', 'count', False,
         r'is past the pool \(limit \S+, \w+, total (\d+)\)'),
    Sign('textures', 'Buffer-backed texture entry warnings', r'Buffer-backed texture entry ', 'count'),
    Sign('textures', 'Buffer-backed texture entry, reasons', r'Buffer-backed texture entry .*sampling a null view \(([^)]*)\)', 'distinct'),
)
HEALTH_GROUPS = ('shaders', 'storage', 'textures')
POLICY_LINE = re.compile(r'\[Policy\] effective: (.*)$')
POLICY_ENTRY = re.compile(r'(\w+)=(\S+) \(origin: ([^;)]+)')
_COMPILED = [(sign, re.compile(sign.pattern), re.compile(sign.total) if sign.total else None) for sign in HEALTH]


def collect_health(lines):
    """Per sign: (lines that matched, captured values in order, last running total or None)."""
    found = [[0, [], None] for _ in HEALTH]
    for line in lines:
        for slot, (sign, rx, total_rx) in zip(found, _COMPILED):
            if not (m := rx.search(line)):
                continue
            slot[0] += 1
            if m.groups():
                slot[1].append(m[1])
            if total_rx and (t := total_rx.search(line)):
                slot[2] = int(t[1])
    return found


def render_sign(sign, count, values, total):
    """The text of one sign, or None when it is zero (a sign is shown only when it is not zero)."""
    if sign.kind == 'count':
        if count == 0:
            return None
        return f'{sign.label}: {count} lines' + (f", the emulator's own count {total}" if total is not None else '')
    if sign.kind == 'distinct':
        distinct = list(dict.fromkeys(values))
        if not distinct:
            return None
        names = f' ({", ".join(distinct)})' if len(distinct) <= 8 else ''
        return f'{sign.label}: {len(distinct)} distinct in {count} lines{names}'
    numbers = [int(v) for v in values]
    if not numbers or max(numbers) == 0:
        return None
    if sign.kind == 'last':
        return f'{sign.label}: {numbers[-1]} (last value of the counter)'
    if sign.kind == 'sum':
        return f'{sign.label}: {sum(numbers)} (summed over {len([n for n in numbers if n])} logged lines; budgeted lines make it a lower bound)'
    if sign.kind == 'max':
        return f'{sign.label}: up to {max(numbers)}/s'
    if sign.kind == 'range':
        nonzero = [n for n in numbers if n]
        return f'{sign.label}: {min(nonzero)} to {max(nonzero)}/s in {len(nonzero)} of {len(numbers)} reports'
    raise ValueError(f'unknown sign kind {sign.kind}')


def health_lines(lines):
    """The health signs of a run, one line per group and one for the policies (--summary). A sign is shown only when it
    is not zero; a clean group says "none"; the per-second signs say "statistics off" when the log has no report
    line, and "not in this log" for a sign the build did not print (absent is not zero)."""
    stats_on = any(REPORT.match(line) for line in lines)
    headers_seen = report_headers(lines)
    levels = [h[1] for h in headers_seen]
    found = collect_health(lines)
    out = []
    for group in HEALTH_GROUPS:
        entries = [(sign, slot) for sign, slot in zip(HEALTH, found) if sign.group == group]
        has_stats = any(sign.stats for sign, _ in entries)
        shown = []
        for sign, (count, values, total) in entries:
            if sign.stats and not stats_on:
                continue
            text = render_sign(sign, count, values, total)
            if text:
                shown.append(text)
        notes = []
        if not stats_on and has_stats:
            if all(sign.stats for sign, _ in entries):
                out.append(f'   health {group}: statistics off (no "Back thread:" report in the log; EDEN_BACK_THREAD_STATS=1 '
                           'was not set), nothing counted')
                continue
            notes.append('per-second counters not available: statistics off')
        if stats_on:
            missing = [sign.label for sign, (count, _, _) in entries if sign.stats and count == 0]
            if missing:
                where = absence_text(levels, [h[2] for h in headers_seen])
                notes.append(f'not in this log{where}: ' + ', '.join(missing))
        out.append(f'   health {group}: ' + ('; '.join(shown) or 'none') + (f' [{"; ".join(notes)}]' if notes else ''))
    effective = [m[1] for line in lines if (m := POLICY_LINE.search(line))]
    if not effective:
        out.append('   health policies: no "[Policy] effective" line in the log')
    else:
        changed = [f'{m[1]}={m[2]} (origin {m[3]})' for m in POLICY_ENTRY.finditer(effective[-1]) if m[3].strip() != 'default']
        out.append('   health policies not at their default origin: ' + (', '.join(changed) or 'none'))
        # The values too: a build that changed a default shows (macro_query_reads=stale against =exact) though both origins
        # say "default".
        out.append('   health policies effective values: ' + ', '.join(f'{m[1]}={m[2]}' for m in POLICY_ENTRY.finditer(effective[-1])))
    return out + session_health_lines(lines)


# R5 (docs/architecture-plan.md 12.6.6): the emulator's own [Health] block, printed once when a game session ends
# (src/video_core/health.h, FormatHealth). It opens with its summary line; the signs above stay for older logs.
SESSION_HEALTH = re.compile(r'\[Health\] (.*?)\s*$')
SESSION_SUMMARY = 'session summary: '


def session_health_lines(lines):
    """The last [Health] block of the log, one health line per line of it, or a line saying it is absent (a build
    before R5, or a run that did not close from the menu: absent is not healthy)."""
    blocks = []
    for line in lines:
        if not (m := SESSION_HEALTH.search(line)):
            continue
        if m[1].startswith(SESSION_SUMMARY):
            blocks.append([])
        if blocks:
            blocks[-1].append(m[1])
    if not blocks:
        return ['   health session: no [Health] block in the log (a build before R5, or the run did not close from the menu)']
    last = blocks[-1]
    sessions = f' (the last of {len(blocks)} sessions in the log)' if len(blocks) > 1 else ''
    out = [f'   health session summary{sessions}: ' + last[0][len(SESSION_SUMMARY):]]
    out += [f'   health session {text}' for text in last[1:]]
    return out


# Closed windows only: the partial one is printed by End, not by a present, so its time is not the window's end.
WINDOW_LINE = re.compile(r'^\[ *([\d.]+)\].*\[FrameStats\] #\d+ ([\d.]+) s: (\d+) intervalos.*, max ([\d.]+) ms')
CSV_WINDOW = re.compile(r'window_us=(\d+)')


def session_windows(lines):
    """The first session's Begin time and its closed windows as (line time, duration s, intervals, longest ms)."""
    start = next((k for k, line in enumerate(lines) if '[FrameStats] ligado' in line), None)
    if start is None:
        return None, None, []
    stop = next((k for k in range(start + 1, len(lines)) if '[FrameStats] ligado' in lines[k]), len(lines))
    size = FRAME_WINDOW_SIZE.search(lines[start])
    windows = [(float(m[1]), float(m[2]), int(m[3]), float(m[4]))
               for line in lines[start + 1:stop] if (m := WINDOW_LINE.match(line))]
    begin = float(re.match(r'\[\s*([\d.]+)\]', lines[start])[1])
    return begin, int(size[1]) * 1_000_000 if size else None, windows


def read_csv(path):
    """Rows of the frame CSV as (t us since the first present, interval ms) and the window size of its header.
    t_ms is printed to 1 us, so the times are exact; the first row (t = 0, no interval) is the first present."""
    with open(path, encoding='utf-8-sig') as handle:
        return read_csv_text(handle.read())


def read_csv_text(text):
    times, intervals, window_us = [], [], None
    for row in text.splitlines():
        if row.startswith('#'):
            if m := CSV_WINDOW.search(row):
                window_us = int(m[1])
            continue
        cells = row.strip().split(',')
        if len(cells) == 2 and cells[0][:1].isdigit():
            times.append(round(float(cells[0]) * 1000))
            intervals.append(float(cells[1]) if cells[1] else None)
    return times, intervals, window_us


def replay_windows(times, intervals, window_us):
    """The closed windows the recorder made from these presents, by its own rule (frame_stats.h, WindowAccumulator):
    the first present opens window 1; an interval belongs to the window in which it ends; the interval that makes
    t - open >= window closes it and the next window opens at that present. Returns (open us, close us, n, longest ms)."""
    out, open_t, members = [], None, []
    for t, interval in zip(times, intervals):
        if open_t is None:
            open_t = t
            continue
        members.append(interval)
        if t - open_t >= window_us:
            out.append((open_t, t, len(members), max(members)))
            open_t, members = t, []
    return out


def check_csv(lines, times, intervals, csv_window):
    """Places the CSV on the log's time base and checks that it is this run's. Returns (origin s or None, notes, ok).

    1. Identity: the windows replayed from the CSV must be the log's closed windows one by one: the same interval count,
       the duration the line prints (to its 1 ms) and the longest interval (to its 0.1 ms). Nothing is snapped, so a CSV
       whose windows close elsewhere fails however its counts come out.
    2. Origin: each line is printed by the present that closes its window, so line time minus the replayed close time
       is the log time of the first present; the median over the windows is the origin.
    3. Consistency (not a proof of the anchor, docs/perf-ledger.md 3 item 7, Perf-D3): every line sits within 0.25 s of
       origin + its close time. It measures how far apart the log's clock and the presents drift, which is tens of ms."""
    begin, log_window, windows = session_windows(lines)
    if begin is None:
        return None, ['   no [FrameStats] session in the log: no frame CSV is read'], True
    window_us = csv_window or log_window
    if not windows or window_us is None:
        return begin, ['   CSV anchored at the session Begin (no closed window in the log): per-frame figures may be '
                       'shifted by the time to the first present; self-check not run'], True
    if csv_window and log_window and csv_window != log_window:
        return None, [f'   SELF-CHECK FAILED: the CSV window is {csv_window} us and the log\'s {log_window} us'], False
    replayed = replay_windows(times, intervals, window_us)
    wrong = [k for k, (line_t, seconds, n, longest) in enumerate(windows)
             if k >= len(replayed) or replayed[k][2] != n
             or abs((replayed[k][1] - replayed[k][0]) / 1e6 - seconds) > 0.0006
             or abs(replayed[k][3] - longest) > 0.051]
    if wrong:
        k = wrong[0]
        got = (f'{replayed[k][2]} intervals, {(replayed[k][1] - replayed[k][0]) / 1e6:.3f} s, max {replayed[k][3]:.1f} ms'
               if k < len(replayed) else 'no such window')
        return None, [f'   SELF-CHECK FAILED: {len(wrong)} of {len(windows)} FrameStats windows differ from the CSV replayed '
                      f'by the recorder\'s rule (first, #{k + 1}: the log says {windows[k][2]} intervals, '
                      f'{windows[k][1]:.3f} s, max {windows[k][3]:.1f} ms; the CSV gives {got}): the CSV is not this '
                      'run\'s'], False
    origins = sorted(line_t - replayed[k][1] / 1e6 for k, (line_t, _, _, _) in enumerate(windows))
    origin = origins[len(origins) // 2]
    notes = [f'   CSV t=0 (first present) at {origin:.3f} s of the log; {len(windows)} FrameStats windows match the CSV']
    off = max(abs(line_t - (origin + replayed[k][1] / 1e6)) for k, (line_t, _, _, _) in enumerate(windows))
    if off > 0.25:
        notes.append(f'   SELF-CHECK FAILED: a FrameStats line is {off:.2f} s from the present that closed its window '
                     '(log time and present times are not consistent)')
        return origin, notes, False
    return origin, notes, True


def scene_window(reports, first, threshold, early):
    """The reports the figures are taken from. `first` is the first report above the threshold (the scene start, not
    used: it holds the load). By default the LAST five reports of the scene's last unbroken run above the threshold,
    leaving out the very last one, which can hold the menu or the close: a game still settles for tens of seconds after
    the save loads (shaders, caches), and the start of the scene measured that, not the scene. `early` is the rule of
    before, the five reports right after `first`, kept to reproduce the figures already in the docs."""
    if early:
        return reports[first + 1:first + 6]
    last = max(k for k, r in enumerate(reports) if r[1] > threshold)
    begin = last
    while begin - 1 > first and reports[begin - 1][1] > threshold:
        begin -= 1
    run = reports[max(begin, first + 1):last + 1]
    if len(run) > 5:
        run = run[:-1]
    return run[-5:]


# A window whose first and last report differ by more than this in back time per draw is still settling.
SETTLING = 0.05


def reports_with_posted(lines, reports):
    """The reports with their draws/s replaced by the lent ones plus the ones posted to the render thread (the Render
    thread line of the same report block), so the scene is found by every draw the back prepares. A report whose block has
    no posting part keeps its lent count."""
    headers = report_headers(lines)
    totals = []
    for r in reports:
        block = report_block(lines, headers, r[4])[0]
        found = [int(m[1]) for line in block if (m := POSTED.search(line))]
        totals.append((r[0], r[1] + (found[0] if found else 0), r[2], r[3], r[4]))
    return totals


def analyse(path, args):
    lines = read_lines(path)
    reports = [(float(m[1]), int(m[2]), float(m[3]), float(m[4]), index)
               for index, line in enumerate(lines) if (m := REPORT.match(line))]
    if not reports:
        return f'{path}: no "Back thread:" report (was EDEN_BACK_THREAD_STATS=1 set?)', False
    if args.start is not None:
        window = [r for r in reports if args.start < r[0] <= args.end]
    else:
        # The scene is found by every draw, lent on E plus posted to the render thread: with render_thread=on the
        # "Back thread:" count is only the lent ones, and alone it never passes the threshold.
        totals = reports_with_posted(lines, reports)
        first = next((k for k, r in enumerate(totals) if r[1] > args.threshold), None)
        if first is None:
            return f'{path}: no report above {args.threshold} draws/s (lent plus posted); give --from and --to', False
        chosen = {r[4] for r in scene_window(totals, first, args.threshold, getattr(args, 'early', False))}
        window = [r for r in reports if r[4] in chosen]
    if len(window) < 3:
        return f'{path}: only {len(window)} reports in the window', False
    # With --from/--to the frames are exactly the interval asked, the same one the tail uses, so the mean, the p95 and the
    # 1% low describe the same frames; otherwise the frames of the reports (each covers the 4 s before it).
    if args.start is not None:
        begin, end = args.start, args.end
    else:
        begin, end = window[0][0] - 4.0, window[-1][0]

    csv_path = (path[:-3] if path.endswith('.gz') else path) + '.frametimes1.csv'
    stamps, anchor_notes, csv_ok = [], [], True
    try:
        times, intervals, csv_window = read_csv(csv_path)
    except OSError:
        times = None
    if times:
        offset, anchor_notes, csv_ok = check_csv(lines, times, intervals, csv_window)
        if offset is not None and csv_ok:
            stamps = [t / 1e6 + offset for t, interval in zip(times, intervals) if interval is not None]
    frames = [stamp for stamp in stamps if begin <= stamp <= end]
    ok = csv_ok
    given = ' (given by --from/--to; frames, p95 and tail use this interval)' if args.start is not None else ''
    out = [f'== {path}', f'   window {begin:.0f}..{end:.0f} s of the log{given}, {len(window)} reports']
    out += anchor_notes
    out += settings_lines(lines)
    headers = report_headers(lines)
    blocks, levels, groups = zip(*(report_block(lines, headers, r[4]) for r in window))
    posted = [int(m[1]) for block in blocks for line in block if (m := POSTED.search(line))]
    posted_s = statistics.mean(posted) if posted else None
    # Back time per draw over every draw the back prepares: the lent ones and the posted ones (render_thread=on).
    posted_per_report = []
    for block in blocks:
        found = [int(m[1]) for line in block if (m := POSTED.search(line))]
        posted_per_report.append(found[0] if found else 0)
    per_draw = [busy * 1e4 / max(1, draws + posted_here)
                for (_, draws, busy, _, _), posted_here in zip(window, posted_per_report)]
    draws_s = statistics.mean(r[1] for r in window)
    busy = statistics.mean(r[2] for r in window)
    if len(frames) > 10:
        gaps = sorted(b - a for a, b in zip(frames, frames[1:]))
        fps = len(gaps) / (frames[-1] - frames[0])
        frame_ms = 1000.0 / fps
        out.append(f'   frames {len(gaps)}: {fps:.2f} FPS, mean {frame_ms:.1f} ms, median {1000 * gaps[len(gaps) // 2]:.1f} ms, '
                   f'p95 {1000 * gaps[int(len(gaps) * 0.95)]:.1f} ms')
        if posted_s is None:
            out.append(f'   draws per frame {draws_s / fps:.0f} (lent on E only; posted: not in this log; compare runs '
                       'only when this matches)')
        else:
            out.append(f'   draws per frame {(draws_s + posted_s) / fps:.0f} (lent {draws_s / fps:.0f} on E, posted '
                       f'{posted_s / fps:.0f} to the render thread; compare runs only when this matches)')
    else:
        fps = frame_ms = None
        out.append('   no frame CSV for this window: per-frame figures are missing')
    spread = statistics.stdev(per_draw) / statistics.mean(per_draw)
    # Busy time over every draw, not a draw's own cost: the busy time also holds compute, clears, macros, uploads and the
    # waits inside the batch, and the draws are counted lent plus posted.
    out.append(f'   back thread: busy {busy:.1f}%, {draws_s:.0f} draws/s on E (lent), back busy per draw {statistics.mean(per_draw):.2f} us '
               f'(lent plus posted; includes compute, macros and waits inside the batch, not a pure draw cost; '
               f'per report: {" ".join(f"{value:.2f}" for value in per_draw)}; sd {100 * spread:.1f}%)')
    drift = (per_draw[-1] - per_draw[0]) / statistics.mean(per_draw)
    if abs(drift) > SETTLING:
        out.append(f'   WARNING: the window is still settling: back busy per draw goes from {per_draw[0]:.2f} to '
                   f'{per_draw[-1]:.2f} us ({100 * drift:+.0f}%); stay longer in the scene before closing')
    if frame_ms:
        out.append(f'   back thread per frame: busy {busy / 100 * frame_ms:.1f} ms, not busy {(1 - busy / 100) * frame_ms:.1f} ms')
    drift = (per_draw[-1] - per_draw[0]) / statistics.mean(per_draw)
    monotonic = all(b >= a for a, b in zip(per_draw, per_draw[1:])) or all(b <= a for a, b in zip(per_draw, per_draw[1:]))
    if monotonic and abs(drift) > 0.05:
        out.append(f'   NOT STATIONARY: the back busy per draw moves {100 * drift:+.0f}% across the window, one way; read it as a trend')
    out.append(f'   other busy (the back busy left after the lent draws and the parts the line names; not attributed, and with '
               f'render_thread=on it can include preparing posted draws): {statistics.mean(r[3] for r in window):.1f}%')
    # A figure whose line the level left out is said, not dropped (absent is not zero), with the level that prints it.
    def outside(needed):
        return f'not in this log{absence_text(levels, groups, needed)}' if below_full(levels) else None
    for label, pattern, needed in PER_SECOND_US:
        values = [float(m[1]) for block in blocks for line in block if (m := re.search(pattern, line))]
        if values:
            mean = statistics.mean(values)
            per_frame = f', {mean / 1000.0 / fps:.1f} ms per frame' if fps else ''
            out.append(f'   {label}: {mean / 1e4:.1f}% of a second{per_frame}')
        elif outside(needed):
            out.append(f'   {label}: {outside(needed)}')
    for label, pattern, needed in PERCENT:
        values = [float(m[1]) for block in blocks for line in block if (m := re.search(pattern, line))]
        if values:
            out.append(f'   {label}: {statistics.mean(values):.1f}%')
        elif outside(needed):
            out.append(f'   {label}: {outside(needed)}')
    for label, pattern in PERCENT_ON_R:
        values = [float(m[1]) for block in blocks for line in block if (m := re.search(pattern, line))]
        if values:
            out.append(f'   {label}: {statistics.mean(values):.1f}%')
    out += threads_lines(blocks, fps)
    out += video_memory_lines(blocks)
    return '\n'.join(out), ok


# The played stretch and its tail (AGENTS.md 7, metric 0).
SCENE_FRACTION = 0.25   # a report is "scene" when its draws/s reach this fraction of the run's 75th percentile
MAX_REPORT_GAP_S = 10.0  # reports are 4 s apart; a longer hole between two reports ends a stretch
MIN_STRETCH_REPORTS = 3  # about 12 s: below this there is no stretch to measure
MIN_RUN_REPORTS = 5      # the reports needed to find the run's own level (the percentile)
TAIL_LIMITS_MS = (40, 50, 100)
MIN_TAIL_FRAMES = 1000   # AGENTS.md 7: the 1% low wants ~1,000 frames for 10 in the tail


def scene_runs(reports):
    """Reports as (log time s, draws/s) -> (runs, level, cut). A scene report has draws/s >= SCENE_FRACTION x the 75th
    percentile of the run (Ocarina: loading and menus draw 10 to 700 draws/s against ~40 thousand in the scene). A run is
    consecutive reports from a scene report to a scene report; ONE low report between two scene reports is bridged
    (a 4 s stall inside play is exactly what the tail has to count, and 4 s cannot tell it from a loading screen);
    two or more in a row, or a hole of more than MAX_REPORT_GAP_S between reports, end the run. Low reports at the ends
    are never part of a run."""
    draws = sorted(d for _, d in reports)
    level = draws[min(len(draws) - 1, (3 * len(draws)) // 4)]
    cut = SCENE_FRACTION * level
    runs, current, hole, previous = [], [], [], None
    for report in reports:
        if previous is not None and report[0] - previous > MAX_REPORT_GAP_S:
            if current:
                runs.append(current)
            current, hole = [], []
        previous = report[0]
        if report[1] < cut:
            hole.append(report)
            if len(hole) > 1:
                if current:
                    runs.append(current)
                current, hole = [], []
            continue
        current += (hole if current else []) + [report]
        hole = []
    if current:
        runs.append(current)
    return runs, level, cut


def load_frames(lines, csv_text):
    """The frames of the CSV placed on the log's time base: (frames as (log time s, interval ms), error text or None).
    Uses the same identity check as the window analysis, so a CSV of another run gives no frames."""
    times, intervals, csv_window = read_csv_text(csv_text)
    if not times:
        return None, 'the frame CSV has no frames'
    origin, notes, ok = check_csv(lines, times, intervals, csv_window)
    if not ok or origin is None:
        return None, (notes[0].strip() if notes else 'the frame CSV does not match the log')
    return [(t / 1e6 + origin, iv) for t, iv in zip(times, intervals) if iv is not None], None


def tail_figures(intervals_ms):
    """Counts above each limit per minute and the 1% low (frames.h WorstCount rule: the mean of the worst ceil(n/100)
    intervals, as FPS) over the intervals of the stretch."""
    n = len(intervals_ms)
    minutes = sum(intervals_ms) / 60000.0
    k = max(1, math.ceil(n / 100))
    worst = sorted(intervals_ms, reverse=True)[:k]
    over = [(limit, sum(1 for v in intervals_ms if v > limit)) for limit in TAIL_LIMITS_MS]
    return {'n': n, 'minutes': minutes, 'k': k, 'low': 1000.0 * k / sum(worst), 'mean_fps': n / (minutes * 60.0),
            'over': [(limit, count, count / minutes) for limit, count in over]}


def played_stretch(path, lines, args):
    """The played stretch and its frames: (frames as (log time s, interval ms), begin, end, how, notes), or (None, text)
    when it cannot be established or the CSV is not this run's. With --from/--to the stretch is that interval of the log.
    Without them it is found from the reports (see scene_runs): the longest run of consecutive scene reports, from 4 s
    before its first report (a report covers the 4 s before it) to its last."""
    csv_path = (path[:-3] if path.endswith('.gz') else path) + '.frametimes1.csv'
    try:
        with open(csv_path, encoding='utf-8-sig') as handle:
            frames, error = load_frames(lines, handle.read())
    except OSError:
        return None, 'no frame CSV next to the log'
    if frames is None:
        return None, error
    notes = []
    if args.start is not None:
        begin, end = args.start, args.end
        how = f'given by --from/--to ({begin:g}..{end:g} s of the log)'
    else:
        raw = [(float(m[1]), int(m[2]), float(m[3]), float(m[4]), index)
               for index, line in enumerate(lines) if (m := REPORT.match(line))]
        # Lent plus posted, as the main window: with render_thread=on the lent count alone is a few hundred a second.
        reports = [(r[0], r[1]) for r in reports_with_posted(lines, raw)]
        if len(reports) < MIN_RUN_REPORTS:
            return None, (f'the played stretch cannot be established automatically (only {len(reports)} '
                          '"Back thread:" reports; the statistics may be off): give --from and --to')
        # The same scene test as the window analysis: a run with no report above --threshold draws/s is not a scene
        # (a game stopped at the menu has a relative "scene" of its own, which is not the played stretch).
        if not any(r[1] > args.threshold for r in reports):
            return None, (f'no scene found: no report above {args.threshold} draws/s (lent plus posted); '
                          'give --from and --to')
        runs, level, cut = scene_runs(reports)
        runs = [run for run in runs if any(r[1] > args.threshold for r in run)]
        runs.sort(key=len, reverse=True)
        if not runs or len(runs[0]) < MIN_STRETCH_REPORTS:
            return None, 'no run of scene reports long enough to be the played stretch: give --from and --to'
        run = runs[0]
        begin, end = run[0][0] - 4.0, run[-1][0]
        bridged = sum(1 for r in run if r[1] < cut)
        how = (f'automatic, {begin:.1f}..{end:.1f} s of the log: the longest run of {len(run)} consecutive reports with '
               f'draws/s >= {cut:.0f} ({100 * SCENE_FRACTION:.0f}% of the run\'s 75th percentile, {level})'
               + (f', {bridged} lone low report(s) inside it bridged and kept as stalls' if bridged else ''))
        others = [r for r in runs[1:] if len(r) >= MIN_STRETCH_REPORTS]
        if others:
            notes.append('other scene stretches in the log (not measured): ' + ', '.join(
                f'{r[0][0] - 4:.1f}..{r[-1][0]:.1f} s ({len(r)} reports)' for r in sorted(others, key=lambda r: r[0][0])))
            if len(others[0]) * 2 >= len(run):
                notes.append('WARNING: another stretch is at least half as long; the automatic choice is ambiguous, '
                             'give --from and --to')
    return (frames, begin, end, how, notes), None


def tail_report(path, lines, args):
    """The tail of the played stretch (see played_stretch), as text. Whatever is taken is printed with the figures; when
    the stretch cannot be established, or the CSV is not this run's, nothing is computed and the text says why."""
    head = '   tail of the played stretch (AGENTS.md 7, metric 0): '
    stretch, error = played_stretch(path, lines, args)
    if stretch is None:
        return head + (error + ', no tail' if error == 'no frame CSV next to the log' else 'no tail, ' + error)
    frames, begin, end, how, notes = stretch
    taken = [iv for st, iv in frames if begin <= st <= end]
    before = sum(1 for st, _ in frames if st < begin)
    after = sum(1 for st, _ in frames if st > end)
    if len(taken) < 10:
        return head + f'no tail, only {len(taken)} frames in {begin:g}..{end:g} s'
    fig = tail_figures(taken)
    out = [head + how,
           f'     excluded as outside the stretch: {before} frames before, {after} after (loading, menus and anything the '
           f'rule did not take); {fig["n"]} frames taken, {fig["minutes"] * 60:.1f} s',
           '     ' + ', '.join(f'above {limit} ms {per_min:.0f}/min ({count})' for limit, count, per_min in fig['over'])
           + f'; 1% low {fig["low"]:.1f} FPS (mean of the worst {fig["k"]} frames); mean {fig["mean_fps"]:.1f} FPS']
    if fig['n'] < MIN_TAIL_FRAMES:
        out.append(f'     WARNING: {fig["n"]} frames, under {MIN_TAIL_FRAMES}: the 1% low rests on {fig["k"]} frames')
    out += ['     ' + note for note in notes]
    return '\n'.join(out)


# docs/speed-round.md V4.3 item 7: the shader builds of a run (src/video_core/shader_build_stats.h prints the lines).
SHADER_EVENTS = ('graphics-sync', 'graphics-worker', 'compute', 'new-program', 'graphics-driver', 'compute-driver',
                 'graphics-wait', 'compute-wait')
SHADER_SLOW = re.compile(r'^\[\s*([\d.]+)\].*\[Shaders\] slow: ([a-z-]+) ([\d.]+) ms on the ')
SHADER_BUILDS = re.compile(r'^\[\s*([\d.]+)\].*Shader builds: (.*)$')
SHADER_BUILDS_EVENT = re.compile(r'([a-z-]+) (\d+) in ([\d.]+) ms \(max ([\d.]+) ms')
SHADER_BUILDS_SESSION = re.compile(r'slow lines this session (\d+), over the limit of \d+ (\d+)')
SHADER_LOAD = re.compile(r'\[Shaders\] load: (.*?)\s*$')
SHADER_LOAD_RECORDS = re.compile(r'^(\d+) records read')
SHADER_DELETED = re.compile(r'\[Shaders\] pipeline cache deleted: version (\d+) read, (\d+) expected')
OLD_CACHE_READ = re.compile(r'Pipeline cache read (\d+) entries')
SLOW_FRAME_MS = 100.0
NOT_IN_LOG = 'not in this log (a build before docs/speed-round.md V4.3)'


def cache_state(lines):
    """Cold or warm, and why, from what the pipeline cache load printed (the new lines first, then the older ones)."""
    deleted = [m for line in lines if (m := SHADER_DELETED.search(line))]
    if deleted:
        return f'cold: the pipeline cache was deleted (version {deleted[-1][1]} read, {deleted[-1][2]} expected)'
    if any('Deleting old pipeline cache' in line for line in lines):
        return 'cold: the pipeline cache was deleted ("Deleting old pipeline cache"; the versions are not in this log)'
    if any('Invalid pipeline cache file' in line for line in lines):
        return 'cold: the pipeline cache file was invalid and deleted'
    loads = [m[1] for line in lines if (m := SHADER_LOAD.search(line))]
    if loads and (r := SHADER_LOAD_RECORDS.match(loads[-1])):
        return (f'warm: {r[1]} records read from the pipeline cache' if int(r[1])
                else 'cold: no record read (no pipeline cache file, or an empty one)')
    read = [m[1] for line in lines if (m := OLD_CACHE_READ.search(line))]
    if read:
        return (f'warm: {read[-1]} records read from the pipeline cache ("Pipeline cache read")' if int(read[-1])
                else 'cold: the pipeline cache had no record')
    return 'cold or warm not in this log (no line of the pipeline cache load)'


def shader_lines(path, lines, args):
    """--summary: the block `shaders` (V4.3 item 7): cold or warm, the load line, the builds of the played stretch and
    the attribution of its frames above 100 ms to the [Shaders] slow lines. A slow event covers [t - its ms, t], t being
    the log time of its line (printed at its end); a frame covers [t - its interval, t] on the log's time base (the CSV
    placed by check_csv). A frame is explained by an event that overlaps it. Lines this build does not print are "not in
    this log", never zero."""
    out = ['   shaders: ' + cache_state(lines)]
    loads = [m[1] for line in lines if (m := SHADER_LOAD.search(line))]
    out.append('   shaders load: ' + (loads[-1] + (f' (the last of {len(loads)})' if len(loads) > 1 else '')
                                      if loads else NOT_IN_LOG))
    # Each Shader builds line closes the 4 s report printed just before it: it is placed at that report's time.
    builds, report_t = [], None
    for line in lines:
        if m := REPORT.match(line):
            report_t = float(m[1])
        elif m := SHADER_BUILDS.match(line):
            builds.append((report_t if report_t is not None else float(m[1]), m[2]))
    slow = [(float(m[1]), m[2], float(m[3])) for line in lines if (m := SHADER_SLOW.match(line))]
    stretch, error = played_stretch(path, lines, args)
    if not builds:
        # The Shader builds line is a report line of level medium, group shaders (docs/back-thread-split-plan.md 3.29):
        # below level full it is absent for the level, as every other figure (absence_text), not for an old build.
        headers = report_headers(lines)
        levels = [h[1] for h in headers]
        absent = (f'not in this log{absence_text(levels, [h[2] for h in headers])}' if below_full(levels)
                  else NOT_IN_LOG)
        out.append('   shaders builds: ' + (absent if any(REPORT.match(line) for line in lines)
                                            else 'statistics off (no "Back thread:" report), nothing counted'))
        out.append('   shaders attribution: ' + ('no Shader builds line, so no [Shaders] slow line either: ' + absent
                                                 if not slow else 'the build prints [Shaders] slow lines but no Shader '
                                                 'builds line: not this tool\'s format'))
        return out
    if stretch is None:
        begin, end, taken_frames, where = None, None, None, f'the whole log (no played stretch: {error})'
    else:
        frames, begin, end, how, _ = stretch
        taken_frames = [(st, iv) for st, iv in frames if begin <= st <= end]
        where = f'the played stretch, {how}'
    inside = [text for t, text in builds if begin is None or begin < t <= end]
    totals = {name: [0, 0.0, 0.0] for name in SHADER_EVENTS}
    for text in inside:
        for m in SHADER_BUILDS_EVENT.finditer(text):
            if m[1] in totals:
                slot = totals[m[1]]
                slot[0] += int(m[2])
                slot[1] += float(m[3])
                slot[2] = max(slot[2], float(m[4]))
    session = [m for _, text in builds if (m := SHADER_BUILDS_SESSION.search(text))]
    lines_total = (f'; [Shaders] slow lines in the session {session[-1][1]}, past the limit {session[-1][2]}'
                   if session else '')
    out.append(f'   shaders builds over {where} ({len(inside)} "Shader builds" lines): '
               + ', '.join(f'{name} {n} in {ms:.1f} ms (max {longest:.1f} ms)' for name, (n, ms, longest) in totals.items())
               + lines_total)
    if taken_frames is None:
        out.append(f'   shaders attribution: no frames to attribute ({error})')
        return out
    events = [(t - ms / 1000.0, t, name) for t, name, ms in slow]
    long_frames = [(st - iv / 1000.0, st) for st, iv in taken_frames if iv > SLOW_FRAME_MS]
    by_kind = {}
    explained = 0
    for start, stop in long_frames:
        kinds = {name for e_start, e_stop, name in events if e_start < stop and e_stop > start}
        explained += 1 if kinds else 0
        for name in kinds:
            by_kind[name] = by_kind.get(name, 0) + 1
    kinds_text = ', '.join(f'{name} {by_kind[name]}' for name in SHADER_EVENTS if name in by_kind) or 'none'
    out.append(f'   shaders attribution: of {len(long_frames)} frames above {SLOW_FRAME_MS:.0f} ms in the stretch, '
               f'{explained} overlap a [Shaders] slow event (by kind, a frame may count under several: {kinds_text}); '
               f'{len(long_frames) - explained} without explanation (only events above 50 ms have a line; '
               f'{len(slow)} slow lines in the log)')
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('logs', nargs='+')
    parser.add_argument('--threshold', type=int, default=40000)
    parser.add_argument('--early', action='store_true',
                        help='the window of before: the five reports right after the scene start')
    parser.add_argument('--from', dest='start', type=float)
    parser.add_argument('--to', dest='end', type=float)
    parser.add_argument('--summary', action='store_true',
                        help='print the options, the signs of trouble and the FPS timeline of each log; then the '
                             'window analysis when the log has one')
    args = parser.parse_args()
    if (args.start is None) != (args.end is None):
        parser.error('--from and --to go together')
    status = 0
    for path in args.logs:
        if args.summary:
            print(summary(path))
            print('\n'.join(shader_lines(path, read_lines(path), args)))
        text, ok = analyse(path, args)
        print(text)
        tail = tail_report(path, read_lines(path), args)
        print(tail)
        # A summary is asked for whatever the run was: a log with no window to analyse is not a failure of it. A failed
        # self-check is, in both modes: its figures are not to be trusted.
        failed = 'SELF-CHECK FAILED' in text or 'SELF-CHECK FAILED' in tail
        status |= 0 if (ok or args.summary) and not failed else 1
    return status


if __name__ == '__main__':
    sys.exit(main())
