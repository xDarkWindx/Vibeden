#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""One table per run from a log of EDEN_BACK_THREAD_STATS=1 and its frame CSV (AGENTS.md 7, docs/perf-ledger.md).

The window is the five 4 s reports after the first one above --threshold draws/s (the scene start), or --from/--to in
log seconds for a scene that never crosses it. Everything is read from the log and the CSV; nothing is estimated.
Per-frame figures divide a per-second counter by the frames the CSV has in the window, so a cost outside the back
thread shows up even when the time per draw does not move.

Usage: perf_report.py LOG[.gz] [LOG ...] [--threshold 40000] [--from S --to S]
The CSV is LOG + '.frametimes1.csv' (strip '.gz' first). Exit code 1 when a self-check fails.
"""
import argparse
import gzip
import re
import statistics
import sys

REPORT = re.compile(r'\[\s*([\d.]+)\].*Back thread: (\d+) draws/s; busy ([\d.]+)%.*other busy[^0-9]*([\d.]+)%')
# Counters summed over the window, as (label, pattern with one group of microseconds per second).
PER_SECOND_US = [
    ('front waiting on the back (split drains)', r'Split front: \d+ drains/s waiting (\d+) us/s'),
    ('front waiting for guest submissions', r'front waiting for guest submissions \d+ times/s, (\d+) us/s'),
    ('guest threads waiting for the cache locks (OnCPUWrite, all threads)', r'OnCPUWrite \d+/s waiting (\d+) us/s'),
    ('other threads in Wait(tick)', r'Wait\(tick\) on other threads [\d.]+/s (\d+) us/s'),
    ('PrepareCounter (occlusion segments)', r'PrepareCounter (\d+) us/s'),
]
PERCENT = [
    ('query prepare span', r'query prepare ([\d.]+)%'),
    ('lock wait span', r'lock wait ([\d.]+)%'),
    ('Vulkan worker busy', r'Vulkan worker: busy ([\d.]+)%'),
]
FRAME_STATS = re.compile(r'\[\s*([\d.]+)\].*\[FrameStats\] #\d+ [\d.]+ s: \d+ intervalos, ([\d.]+) FPS')


def read_lines(path):
    opener = gzip.open if path.endswith('.gz') else open
    with opener(path, 'rt', encoding='utf-8', errors='replace') as handle:
        return handle.read().splitlines()


def analyse(path, args):
    lines = read_lines(path)
    reports = [(float(m[1]), int(m[2]), float(m[3]), float(m[4]), index)
               for index, line in enumerate(lines) if (m := REPORT.match(line))]
    if not reports:
        return f'{path}: no "Back thread:" report (was EDEN_BACK_THREAD_STATS=1 set?)', False
    if args.start is not None:
        window = [r for r in reports if args.start < r[0] <= args.end]
    else:
        first = next((k for k, r in enumerate(reports) if r[1] > args.threshold), None)
        if first is None:
            return f'{path}: no report above {args.threshold} draws/s; give --from and --to', False
        window = reports[first + 1:first + 6]
    if len(window) < 3:
        return f'{path}: only {len(window)} reports in the window', False
    begin, end = window[0][0] - 4.0, window[-1][0]

    session = next((line for line in lines if '[FrameStats] ligado' in line), None)
    csv_path = (path[:-3] if path.endswith('.gz') else path) + '.frametimes1.csv'
    stamps = []
    if session:
        offset = float(re.match(r'\[\s*([\d.]+)\]', session)[1])
        try:
            with open(csv_path, encoding='utf-8-sig') as handle:
                for row in handle:
                    cells = row.strip().split(',')
                    if len(cells) == 2 and cells[1] and cells[0][0].isdigit():
                        stamps.append(float(cells[0]) / 1000.0 + offset)
        except OSError:
            pass
    frames = [stamp for stamp in stamps if begin <= stamp <= end]
    ok = True
    out = [f'== {path}', f'   window {begin:.0f}..{end:.0f} s of the log, {len(window)} reports']
    per_draw = [busy * 1e4 / draws for _, draws, busy, _, _ in window]
    draws_s = statistics.mean(r[1] for r in window)
    busy = statistics.mean(r[2] for r in window)
    if len(frames) > 10:
        gaps = sorted(b - a for a, b in zip(frames, frames[1:]))
        fps = len(gaps) / (frames[-1] - frames[0])
        frame_ms = 1000.0 / fps
        out.append(f'   frames {len(gaps)}: {fps:.2f} FPS, mean {frame_ms:.1f} ms, median {1000 * gaps[len(gaps) // 2]:.1f} ms, '
                   f'p95 {1000 * gaps[int(len(gaps) * 0.95)]:.1f} ms')
        out.append(f'   draws per frame {draws_s / fps:.0f} (compare runs only when this matches)')
        matches = [m for m in map(FRAME_STATS.match, lines) if m]
        logged = [float(m[2]) for m in matches if begin + 5 <= float(m[1]) <= end]
        if logged and abs(statistics.mean(logged) - fps) > 0.03 * fps:
            ok = False
            out.append(f'   SELF-CHECK FAILED: the CSV gives {fps:.2f} FPS, the [FrameStats] lines {statistics.mean(logged):.2f} '
                       '(the window is not stationary, or the CSV and the log are not from the same run)')
    else:
        fps = frame_ms = None
        out.append('   no frame CSV for this window: per-frame figures are missing')
    spread = statistics.stdev(per_draw) / statistics.mean(per_draw)
    out.append(f'   back thread: busy {busy:.1f}%, {draws_s:.0f} draws/s, {statistics.mean(per_draw):.2f} us per draw '
               f'(per report: {" ".join(f"{value:.2f}" for value in per_draw)}; sd {100 * spread:.1f}%)')
    if frame_ms:
        out.append(f'   back thread per frame: busy {busy / 100 * frame_ms:.1f} ms, not busy {(1 - busy / 100) * frame_ms:.1f} ms')
    drift = (per_draw[-1] - per_draw[0]) / statistics.mean(per_draw)
    monotonic = all(b >= a for a, b in zip(per_draw, per_draw[1:])) or all(b <= a for a, b in zip(per_draw, per_draw[1:]))
    if monotonic and abs(drift) > 0.05:
        out.append(f'   NOT STATIONARY: the time per draw moves {100 * drift:+.0f}% across the window, one way; read it as a trend')
    out.append(f'   other busy (methods outside draws, not attributed): {statistics.mean(r[3] for r in window):.1f}%')
    blocks = [lines[r[4]:r[4] + 32] for r in window]
    for label, pattern in PER_SECOND_US:
        values = [float(m[1]) for block in blocks for line in block if (m := re.search(pattern, line))]
        if values:
            mean = statistics.mean(values)
            per_frame = f', {mean / 1000.0 / fps:.1f} ms per frame' if fps else ''
            out.append(f'   {label}: {mean / 1e4:.1f}% of a second{per_frame}')
    for label, pattern in PERCENT:
        values = [float(m[1]) for block in blocks for line in block if (m := re.search(pattern, line))]
        if values:
            out.append(f'   {label}: {statistics.mean(values):.1f}%')
    return '\n'.join(out), ok


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('logs', nargs='+')
    parser.add_argument('--threshold', type=int, default=40000)
    parser.add_argument('--from', dest='start', type=float)
    parser.add_argument('--to', dest='end', type=float)
    args = parser.parse_args()
    if (args.start is None) != (args.end is None):
        parser.error('--from and --to go together')
    status = 0
    for path in args.logs:
        text, ok = analyse(path, args)
        print(text)
        status |= 0 if ok else 1
    return status


if __name__ == '__main__':
    sys.exit(main())
