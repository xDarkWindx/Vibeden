#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Who waits for whom, from the context switches of a Windows kernel ETL capture (docs/critical-path-study.md 8.2).

  python3 -I tools/etl-ledger/etl_ledger.py <kernel.etl> [--frames N] [--process vibeden] [--ticks-per-ms 10000]

Reads the buffers of the ETL directly (no Windows API): context switches (hook 0x524), ready-thread events (0x532) and the
thread and process rundown (names). For the emulator's GPU threads it prints the time on the CPU, the voluntary waits
grouped by the thread that woke each one, and what the front (GPU) was doing while the back (GPUBack) waited, and the
reverse. With --frames the times are per frame (frames presented in the capture, counted elsewhere); without it, per
second. The waker of a wait is the thread that was running on the processor that logged the ready event; `idle` means
an interrupt or a timer ended the wait (a driver wait or a sleep).

What it does not see: a thread that spins instead of sleeping counts as on the CPU (the back's loop and the front's
WaitForPosition both spin first), so the waits here are a lower bound. The capture itself slows the game (the profiler
that records it; +17% to +33% measured on 2026-11-22). Timestamps are taken as 100 ns ticks (QPC at 10 MHz); a capture
with another clock needs --ticks-per-ms. The trace is data: nothing in it is executed. Not a harness and has no test.
"""
import argparse
import collections
import struct
import sys

KEY_THREADS = ['GPU', 'GPUBack', 'GPURender', 'GPUFencingThread', 'VulkanWorker', 'VulkanPresent', 'CPUCore_0']
WAITING = 5  # KTHREAD_STATE Waiting: the thread gave the processor up; anything else was preempted


def wide_string(blob):
    end = 0
    while end + 1 < len(blob) and (blob[end] or blob[end + 1]):
        end += 2
    return blob[:end].decode('utf-16-le', 'replace')


def read_events(path):
    data = open(path, 'rb').read()
    switches, readies, threads, processes = [], [], {}, {}
    offset = 0
    while offset + 0x48 <= len(data):
        buffer_size, saved = struct.unpack_from('<II', data, offset)
        if buffer_size == 0 or saved > buffer_size:
            sys.exit(f'etl-ledger: not an ETL buffer at byte {offset}')
        cpu = data[offset + 0x28]
        pos, end = offset + 0x48, offset + saved
        while pos + 8 <= end:
            header = data[pos + 2]
            if header in (0x11, 2):  # PERFINFO64, SYSTEM64
                size, hook = struct.unpack_from('<HH', data, pos + 4)
                payload = pos + (16 if header == 0x11 else 32)
                stamp = struct.unpack_from('<q', data, pos + (8 if header == 0x11 else 16))[0]
                if hook == 0x524:
                    new, old, _, _, _, _, reason, _, state = struct.unpack_from('<IIbbBbbbb', data, payload)
                    switches.append((stamp, cpu, new, old, state))
                elif hook == 0x532:
                    readies.append((stamp, cpu, struct.unpack_from('<I', data, payload)[0]))
                elif hook in (0x501, 0x502, 0x503, 0x504):
                    pid, tid = struct.unpack_from('<II', data, payload)
                    name = wide_string(data[payload + 72:pos + size]) if size > (payload - pos) + 72 else ''
                    if tid not in threads or name:
                        threads[tid] = (pid, name)
                elif hook == 0x548:
                    pid, tid = struct.unpack_from('<II', data, payload)
                    threads[tid] = (pid, wide_string(data[payload + 8:pos + size]))
                elif hook in (0x301, 0x303, 0x304):
                    pid = struct.unpack_from('<I', data, payload + 8)[0]
                    blob = data[payload:pos + size]
                    at = blob.find(b'.exe' + bytes(1))
                    if at > 0:
                        start = at
                        while start > 0 and 32 < blob[start - 1] < 127:
                            start -= 1
                        processes[pid] = blob[start:at + 4].decode('ascii', 'replace')
            else:
                size = struct.unpack_from('<H', data, pos)[0]
            if size < 8:
                break
            pos += (size + 7) & ~7
        offset += buffer_size
    return switches, readies, threads, processes


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('etl')
    parser.add_argument('--frames', type=float, default=0.0)
    parser.add_argument('--process', default='vibeden')
    parser.add_argument('--ticks-per-ms', type=float, default=10000.0)
    args = parser.parse_args()
    switches, readies, threads, processes = read_events(args.etl)
    pids = [pid for pid, image in processes.items() if args.process.lower() in image.lower()]
    if not pids:
        sys.exit(f'etl-ledger: no process named like {args.process!r} in the capture')
    pid = pids[0]
    names = {tid: name for tid, (owner, name) in threads.items() if owner == pid and name}
    tid_of = {name: tid for tid, name in names.items()}

    def label(tid):
        if tid is None:
            return 'unknown'
        if tid == 0:
            return 'idle'
        return names.get(tid, 'other')

    events = [(s, 0, cpu, new, old, state) for s, cpu, new, old, state in switches]
    events += [(s, 1, cpu, tid, 0, 0) for s, cpu, tid in readies]
    events.sort(key=lambda e: (e[0], e[1]))
    first, last = events[0][0], events[-1][0]
    span_ms = (last - first) / args.ticks_per_ms
    unit = args.frames if args.frames else span_ms / 1000.0
    unit_name = 'ms per frame' if args.frames else 'ms per second'
    running, run_start, off_start, last_ready = {}, {}, {}, {}
    on_cpu = collections.Counter()
    waits = collections.defaultdict(list)  # tid -> (start, end, waker label)
    for stamp, kind, cpu, a, b, state in events:
        if kind == 1:
            last_ready[a] = (stamp, running.get(cpu, 0))
            continue
        running[cpu] = a
        if b in run_start:
            on_cpu[b] += stamp - run_start.pop(b)
        off_start[b] = (stamp, state)
        if a in off_start:
            start, old_state = off_start.pop(a)
            ready = last_ready.get(a)
            waker = label(ready[1]) if ready and ready[0] >= start else 'unknown'
            waits[a].append((start, stamp, waker if old_state == WAITING else 'preempted'))
        run_start[a] = stamp

    def per_unit(ticks):
        return ticks / args.ticks_per_ms / unit

    print(f'capture {span_ms:.1f} ms, process {processes[pid]} ({pid}); times in {unit_name}')
    for name in KEY_THREADS:
        tid = tid_of.get(name)
        if tid is None:
            continue
        waited = sum(e - s for s, e, w in waits[tid] if w != 'preempted')
        print(f'{name:17} on the CPU {per_unit(on_cpu[tid]):6.2f} ({100.0 * on_cpu[tid] / (last - first):4.1f}%), '
              f'waiting {per_unit(waited):6.2f} in {len(waits[tid]) / unit:6.1f} waits')
    for name in ('GPU', 'GPUBack', 'GPURender'):
        tid = tid_of.get(name)
        if tid is None:
            continue
        by = collections.defaultdict(lambda: [0, 0])
        for s, e, w in waits[tid]:
            by[w][0] += 1
            by[w][1] += e - s
        print(f'-- {name}: waits by who woke it (count, total, ms each)')
        for waker, (count, ticks) in sorted(by.items(), key=lambda x: -x[1][1])[:6]:
            print(f'   {waker:18} {count / unit:7.1f} {per_unit(ticks):7.2f} {ticks / args.ticks_per_ms / count:7.3f}')

    def crossed(target, other):
        result = collections.defaultdict(collections.Counter)
        theirs = sorted(waits[tid_of[other]])
        index = 0
        for start, end, waker in sorted(waits[tid_of[target]]):
            covered = 0
            while index < len(theirs) and theirs[index][1] <= start:
                index += 1
            cursor = index
            while cursor < len(theirs) and theirs[cursor][0] < end:
                overlap = min(end, theirs[cursor][1]) - max(start, theirs[cursor][0])
                if overlap > 0:
                    result[waker]['waiting for ' + theirs[cursor][2]] += overlap
                    covered += overlap
                cursor += 1
            result[waker]['on the CPU'] += (end - start) - covered
        return result

    if 'GPU' in tid_of and 'GPUBack' in tid_of:
        for target, other in (('GPUBack', 'GPU'), ('GPU', 'GPUBack')):
            print(f'== while {target} waited (by who woke it), {other} was:')
            for waker, parts in sorted(crossed(target, other).items(), key=lambda x: -sum(x[1].values())):
                total = per_unit(sum(parts.values()))
                if total < 0.15:
                    continue
                detail = ', '.join(f'{what} {per_unit(t):.2f}' for what, t in parts.most_common(4) if per_unit(t) >= 0.05)
                print(f'   woken by {waker:18} {total:6.2f}: {detail}')


if __name__ == '__main__':
    main()
