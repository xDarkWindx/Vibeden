#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Assertion-only mutations of the production ledger, progress protocol and GLSL reducer."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
from catch2_executor import case_spec, list_cases, run_case, run_controls
import header_mutants

OUT = Path(os.environ.get('QUERY_SEGMENTS_OUT', '/tmp/query-segments-harness')) / 'mutants'
OUT.mkdir(parents=True, exist_ok=True)
ENV = os.environ.copy()
PROTOCOL = run_controls(OUT / 'controls', ENV)
HEADER = ROOT / 'src/video_core/query_cache/sample_segments.h'
SOURCE = ROOT / 'src/tests/video_core/query_segments.cpp'
CXX = ENV.get('CXX', 'g++')


def build_header(name, text):
    folder = OUT / name
    target = folder / 'video_core/query_cache/sample_segments.h'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text)
    binary = folder / 'tests'
    binary.unlink(missing_ok=True)
    with (folder / 'build.log').open('w') as log:
        subprocess.run([CXX, '-std=c++20', '-O2', '-pthread', '-I', str(folder), '-I', str(ROOT / 'src'),
                        str(SOURCE), '-lCatch2Main', '-lCatch2', '-o', str(binary)], check=True,
                       stdout=log, stderr=subprocess.STDOUT)
    return binary


def check(binary, name, case, env=ENV):
    result = run_case(binary, case_spec(case), env, OUT / (name + '.xml'), PROTOCOL)
    if result != 'kill':
        raise RuntimeError(f'{name} survived in {case}')
    print(f'{name}: assertion kill: {case}', flush=True)


original = HEADER.read_text()
control = build_header('control', original)
cases = list_cases(control, '[query-segments]', ENV)
for i, case in enumerate(cases):
    if run_case(control, case_spec(case), ENV, OUT / f'control-{i}.xml', PROTOCOL) != 'pass':
        raise RuntimeError('unmutated control failed')
print(f'control: 0/{len(cases)} cases failed', flush=True)
logical = 'Sample segments preserve recycled logical spans and endpoints'
tail = 'Sample reports freeze before tail and one slice adds carry'
epoch = 'Sample old epochs complete after reset without changing snapshots'
retire = 'Sample retirement requires all three completion phases'
budget = 'Sample full packet budget is drained before another reservation'
slots = 'Sample ring slots go back only after the three conditions and are reused'
mutations = [
    ('physical-bank-order', 'packet->spans = std::move(tail);',
     'packet->spans = std::move(tail); std::sort(packet->spans.begin(), packet->spans.end(), '
     '[](const Span& a, const Span& b) { return a.bank < b.bank; });', logical),
    ('old-report-endpoint', 'std::size_t ReportOffset() const { return 0; }',
     'std::size_t ReportOffset() const { return (spans.front().first + count - 1) * 8; }', logical),
    ('cursor-not-advanced', 'cursor = position;', '/* cursor not advanced */', logical),
    ('tail-lost', 'packet->report = report;', 'packet->report = report; if (!report) packet->spans.clear();', tail),
    ('tail-counted-twice', 'packet->spans = std::move(tail);', 'packet->spans = tail;', tail),
    ('cpu-raw-without-carry', 'if (packet.epoch != epoch)', 'if (true)', tail),
    ('reset-affects-old-epoch', '++epoch;', '/* no new epoch */', epoch),
    ('free-before-cpu-consumer', 'cpu_done.load(std::memory_order_acquire)', 'true', retire),
    ('free-before-gpu-consumer', 'gpu_done.load(std::memory_order_acquire)', 'true', retire),
    ('free-before-publication', 'published.load(std::memory_order_acquire)', 'true', retire),
    ('recycled-generation-accepted', 'span.generation != generation', 'false',
     'Sample generation mismatch is an explicit refusal'),
    ('cap-resets-total', '        checkpoint();', '        ledger.Reset();',
     'Sample pressure progresses without reports and across many epochs'),
    ('no-commit-before-wait', '    commit();', '    /* commit omitted */', budget),
    ('wait-before-commit', '    commit();\n    wait(*last);', '    wait(*last);\n    commit();', budget),
    ('packet-budget-not-drained', 'if (ledger.InFlight() == MaxPackets) drain();',
     'if (false) drain();', budget),
    # Inventory 7.5.29: the 64-slot ring and its mask.
    ('drain-with-ring-at-63', 'if (ledger.InFlight() == MaxPackets) drain();',
     'if (ledger.InFlight() == MaxPackets - 1) drain();', budget),
    ('slot-mask-not-marked-at-seal', '        used |= std::uint64_t{1} << buffer;\n', '        /* slot not marked */\n', slots),
    ('slot-mask-not-released', '            used &= ~(std::uint64_t{1} << packets.front()->buffer);\n', '            /* slot kept */\n', slots),
    ('slot-freed-before-publication', '    void Retire() {\n',
     '    void Retire() {\n        for (const auto& p : packets) {\n'
     '            if (p->cpu_done.load() && p->gpu_done.load()) used &= ~(std::uint64_t{1} << p->buffer);\n        }\n', slots),
]
for name, old, new, case in mutations:
    if old not in original:
        raise RuntimeError(f'{name}: mutation target absent')
    mutant = original.replace(old, new, 1)
    if name == 'tail-counted-twice':
        mutant = mutant.replace('        tail.clear();', '        /* tail retained */', 1)
    check(build_header(name, mutant), name, case)

fence_result = header_mutants.main(
    ROOT, ROOT / 'src/video_core/fence_manager.h', 'video_core/fence_manager.h',
    ROOT / 'tools/query-segments-harness/progress.cpp', '[query-segments-progress]',
    {'forced-release-runs-early': ('SignalFence(std::move(func), true);', 'SignalFence(std::move(func));')},
    OUT / 'forced-release', 'forced release', [], warnings=['-Wall', '-Wextra', '-Wno-unused-parameter'],
    compile_args=['-O2'], extra_includes=[ROOT / 'tools/query-publication-harness/stub'])
if fence_result:
    raise SystemExit(fence_result)

# Inventory 7.5.23: no synchronization seals the tail. The two production helpers are mutated back to
# what the code did before, one at a time; the stand-in of progress.cpp calls them in the production order.
SYNC_MUTATIONS = {
    'sync-seals-open-tail': ('    static_cast<void>(ledger);\n    pause();',
                             '    pause();\n    if (ledger.Slices()) seal();'),
    'open-tail-counts-as-pending-sync': ('    static_cast<void>(ledger);\n    return reports_pending;',
                                         '    return reports_pending || ledger.Slices() != 0;'),
}
sync_result = header_mutants.main(
    ROOT, HEADER, 'video_core/query_cache/sample_segments.h',
    ROOT / 'tools/query-segments-harness/progress.cpp', '[query-segments-progress]',
    SYNC_MUTATIONS, OUT / 'sync-tail', 'synchronization and the open tail', [],
    warnings=['-Wall', '-Wextra', '-Wno-unused-parameter'], compile_args=['-O2'],
    extra_includes=[ROOT / 'tools/query-publication-harness/stub'])
if sync_result:
    raise SystemExit(sync_result)

shader = ROOT / 'src/video_core/host_shaders/queries_segment_sum.comp'
gpu_binary = OUT.parent / 'gpu'
if not gpu_binary.is_file():
    raise RuntimeError('run gpu.sh before mutants.py (real Vulkan reducer test required)')
gpu_case = 'Sample GPU snapshots survive tail empty reports and delayed reset'
shader_source = shader.read_text()
for name, old, new in [
    ('gpu-raw-without-carry', ': carry;', ': uvec2(0u);'),
    ('gpu-low-word-overflow-lost', 'uint(low < total.x)', '0u'),
    ('gpu-reset-ignored', 'reset_epoch != 0u', 'false'),
]:
    folder = OUT / name
    folder.mkdir(exist_ok=True)
    modified = folder / 'segment.comp'
    if old not in shader_source:
        raise RuntimeError(f'{name}: mutation target absent')
    modified.write_text(shader_source.replace(old, new, 1))
    spv = folder / 'segment.spv'
    subprocess.run([ENV.get('GLSLANGVALIDATOR', 'glslangValidator'), '-V', '--target-env', 'vulkan1.1',
                    '-o', str(spv), str(modified)], check=True, stdout=subprocess.DEVNULL)
    subprocess.run([ENV.get('SPIRV_VAL', 'spirv-val'), '--target-env', 'vulkan1.1', str(spv)], check=True)
    env = dict(ENV, QUERY_SEGMENTS_SPV=str(spv))
    check(gpu_binary, name, gpu_case, env)
print(f'{len(mutations) + 4 + len(SYNC_MUTATIONS)} mutations killed by normal assertions', flush=True)
