#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Assertion-only mutations of video_core/gpu_timestamp.h (docs/ocarina-walk-design.md 9.1, P-1). Each must be
killed by an assertion in its named case; the unmutated control must fail none. Uses
tools/common/catch2_executor.py."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
from catch2_executor import case_spec, list_cases, run_case, run_controls

OUT = Path(os.environ.get('GPU_TIMESTAMP_OUT', '/tmp/gpu-timestamp-harness')) / 'mutants'
OUT.mkdir(parents=True, exist_ok=True)
ENV = os.environ.copy()
PROTOCOL = run_controls(OUT / 'controls', ENV)
CXX = ENV.get('CXX', 'g++')
HEADER = ROOT / 'src/video_core/gpu_timestamp.h'
TEST = ROOT / 'src/tests/video_core/gpu_timestamp.cpp'


def build(name, text):
    folder = OUT / name
    target = folder / 'video_core/gpu_timestamp.h'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text)
    binary = folder / 'gts'
    binary.unlink(missing_ok=True)
    with (folder / 'build.log').open('w') as log:
        subprocess.run([CXX, '-std=c++20', '-O2', '-I', str(folder), '-I', str(ROOT / 'src'), str(TEST),
                        '-lCatch2Main', '-lCatch2', '-o', str(binary)], check=True, stdout=log,
                       stderr=subprocess.STDOUT)
    return binary


original = HEADER.read_text()
control = build('control', original)
cases = list_cases(control, '[gpu-timestamp]', ENV)
for i, case in enumerate(cases):
    if run_case(control, case_spec(case), ENV, OUT / f'control-{i}.xml', PROTOCOL) != 'pass':
        raise RuntimeError(f'unmutated control failed: {case}')
print(f'control: 0/{len(cases)} cases failed', flush=True)

LEGACY = 'GPU timestamp legacy ticks are divided by 1, 256 and 512'
NATIVE = 'GPU timestamp native divides only the time since the present by 1, 4 and 16'
BEFORE = 'GPU timestamp native at or before the present is the clock itself'
PROPERTY = 'GPU timestamp native trails the clock by at most the time since the present and never decreases'
SESSION = 'GPU timestamp session gets nanoseconds only after a native channel and with the policy'
MUTATIONS = [
    ('native-divisors-swapped', '        return 4;\n    case Settings::GpuClock::Overclock:\n        return 16;',
     '        return 16;\n    case Settings::GpuClock::Overclock:\n        return 4;', [NATIVE]),
    ('legacy-divisors-swapped', '        return 256;\n    case Settings::GpuClock::Overclock:\n        return 512;',
     '        return 512;\n    case Settings::GpuClock::Overclock:\n        return 256;', [LEGACY]),
    ('no-present-guard', '        if (now <= present_ns) {\n            return now;\n        }\n', '', [BEFORE]),
    ('divides-whole-clock', 'return present_ns + (now - present_ns) / NativeClockDivisor(clock);',
     'return now / NativeClockDivisor(clock);', [NATIVE, PROPERTY]),
    ('native-takes-legacy-path', '    if (native_ns) {', '    if (false) {', [NATIVE]),
    ('policy-ignored', 'return policy_nanoseconds && native_seen.load(std::memory_order_relaxed);',
     'return native_seen.load(std::memory_order_relaxed);', [SESSION]),
    ('session-rule-per-channel', '            legacy_seen.store(true, std::memory_order_relaxed);',
     '            legacy_seen.store(true, std::memory_order_relaxed);\n            native_seen.store(false, std::memory_order_relaxed);',
     [SESSION]),
]
for name, old, new, targets in MUTATIONS:
    if original.count(old) != 1:
        raise RuntimeError(f'{name}: mutation target absent or not unique')
    binary = build(name, original.replace(old, new, 1))
    for case in targets:
        if run_case(binary, case_spec(case), ENV, OUT / f'{name}.xml', PROTOCOL) != 'kill':
            raise RuntimeError(f'{name} survived in {case}')
        print(f'{name}: assertion kill: {case}', flush=True)
print(f'{len(MUTATIONS)} mutations killed by normal assertions', flush=True)
