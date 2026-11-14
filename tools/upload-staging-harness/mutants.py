#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Assertion-only mutations for inventory 7.11-B4: of the texture cache's guard
(texture_cache/upload_staging.h) and of the real pool logic that pool.cpp extracts from
vk_staging_buffer_pool.cpp. Each must be killed by an assertion in its named case; the unmutated
control must fail none. Uses tools/common/catch2_executor.py."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
from catch2_executor import case_spec, list_cases, run_case, run_controls

OUT = Path(os.environ.get('UPLOAD_STAGING_OUT', '/tmp/upload-staging-harness')) / 'mutants'
OUT.mkdir(parents=True, exist_ok=True)
ENV = os.environ.copy()
PROTOCOL = run_controls(OUT / 'controls', ENV)
CXX = ENV.get('CXX', 'g++')
GUARD = ROOT / 'src/video_core/texture_cache/upload_staging.h'
POOL = ROOT / 'src/video_core/renderer_vulkan/vk_staging_buffer_pool.cpp'


def build(name, guard_text, pool_text):
    folder = OUT / name
    (folder / 'video_core/texture_cache').mkdir(parents=True, exist_ok=True)
    (folder / 'video_core/texture_cache/upload_staging.h').write_text(guard_text)
    pool = folder / 'pool_source.cpp'
    pool.write_text(pool_text)
    subprocess.run([sys.executable, '-I', str(ROOT / 'tools/upload-staging-harness/extract.py'), str(pool),
                    str(folder / 'extracted.inc')], check=True, stdout=subprocess.DEVNULL)
    binary = folder / 'pool'
    binary.unlink(missing_ok=True)
    with (folder / 'build.log').open('w') as log:
        subprocess.run([CXX, '-std=c++20', '-O2', '-I', str(folder), '-I', str(ROOT / 'src'),
                        str(ROOT / 'tools/upload-staging-harness/pool.cpp'), '-lCatch2Main', '-lCatch2', '-o',
                        str(binary)], check=True, stdout=log, stderr=subprocess.STDOUT)
    return binary


guard = GUARD.read_text()
pool = POOL.read_text()
control = build('control', guard, pool)
cases = list_cases(control, '[upload-staging]', ENV)
for i, case in enumerate(cases):
    if run_case(control, case_spec(case), ENV, OUT / f'control-{i}.xml', PROTOCOL) != 'pass':
        raise RuntimeError(f'unmutated control failed: {case}')
print(f'control: 0/{len(cases)} cases failed', flush=True)

PENDING = 'Upload staging is not reused while the upload that read it after a GPU wait is pending'
EXCEPTION = 'Upload staging is given back on an exception and reused only after its tick'
SMALL = 'Upload staging below the stream region leaves the stream when held deferred'
KEEP = 'Upload staging sweep keeps two idle buffers per level up to 32 MiB, and they are reused'
BUSY = 'Upload staging sweep never deletes buffers in use or held deferred'
OTHERS = 'Staging sweep frees every idle buffer above 32 MiB and outside the upload cache'
# (name, file, old, new, cases)
MUTATIONS = [
    ('guard-not-deferred', 'guard', 'ref{runtime_.UploadStagingBuffer(size, true)}',
     'ref{runtime_.UploadStagingBuffer(size, false)}', [PENDING]),
    ('guard-never-gives-back', 'guard', '        runtime.FreeDeferredStagingBuffer(ref);\n', '', [PENDING, EXCEPTION]),
    ('pool-give-back-keeps-old-tick', 'pool', '    it->tick = scheduler.CurrentTick();\n    it->deferred = false;',
     '    it->deferred = false;', [PENDING]),
    ('pool-deferred-small-uses-stream', 'pool', 'if (!deferred && usage == MemoryUsage::Upload && size <= region_size)',
     'if (usage == MemoryUsage::Upload && size <= region_size)', [SMALL]),
    # docs/speed-round.md V3.1 item 3: the idle upload buffers the sweep keeps.
    ('sweep-keeps-none', 'pool', 'if (&cache == &upload_cache && log2 <= keep_max_log2) {', 'if (false) {', [KEEP]),
    ('sweep-keeps-three', 'pool', 'constexpr size_t keep_per_level = 2;', 'constexpr size_t keep_per_level = 3;',
     [KEEP]),
    ('sweep-deletes-busy', 'pool', 'return scheduler.IsFree(entry.tick) && ++idle > keep_per_level;',
     'return ++idle > keep_per_level;', [BUSY]),
    ('sweep-keeps-64-mib', 'pool', 'log2 <= keep_max_log2) {', 'log2 <= keep_max_log2 + 1) {', [OTHERS]),
    ('sweep-keeps-every-cache', 'pool', 'if (&cache == &upload_cache && log2', 'if (log2', [OTHERS]),
]
for name, target, old, new, targets in MUTATIONS:
    text = guard if target == 'guard' else pool
    if text.count(old) != 1:
        raise RuntimeError(f'{name}: mutation target absent or not unique')
    mutated = text.replace(old, new, 1)
    binary = build(name, mutated if target == 'guard' else guard, mutated if target == 'pool' else pool)
    for case in targets:
        if run_case(binary, case_spec(case), ENV, OUT / f'{name}.xml', PROTOCOL) != 'kill':
            raise RuntimeError(f'{name} survived in {case}')
        print(f'{name}: assertion kill: {case}', flush=True)
print(f'{len(MUTATIONS)} mutations killed by normal assertions', flush=True)
