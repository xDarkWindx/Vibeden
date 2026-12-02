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
syncseal = 'Sample synchronization seals only a tail with a report and refuses a full ring'
zerocase = 'Sample a Reset after a report is a zeroing step and the reports on both sides read their own entry'
resetcase = 'Sample a Reset at 256 steps with a ring that has room seals once and a tail already zeroed asks nothing'
discardcase = 'Sample a Reset with a tail without a report discards it and a repeated Reset spends no second step'
inflightcase = 'Sample a zeroing does not seal, drain or change the epoch, even with packets in flight'
spancase = 'Sample a span runs across a zeroing on packed input and the zeroing mask belongs to its packet'
d11 = 'Sample a Reset whose drain seals the tail does not seal it twice'
endslice = 'Sample a report ends the active slice before it registers'
budgetreport = 'Sample the report after the budget seals the full tail first'
reserve = 'Sample a report drains a full ring before it is registered'
lastslot = 'Sample a full report list sealed into the last free slot reserves the next one'
writes = 'Sample report writes skip rewritten and invalidated reports and keep the later of one region'
crossing = 'Sample reports with crossing destination regions never share a packet'
width = 'Sample the host write of a report is 4 bytes without a timestamp and 8 with one'
crossdrain = 'Sample a crossing report whose drain sealed the tail does not seal again'
copycase = "Sample copies wait on every query or on the packet's newest one only (query_copy_wait)"
mutations = [
    ('physical-bank-order', 'packet->spans = std::move(tail);',
     'packet->spans = std::move(tail); std::sort(packet->spans.begin(), packet->spans.end(), '
     '[](const Span& a, const Span& b) { return a.bank < b.bank; });', logical),
    ('report-offset-always-zero', 'std::size_t ReportOffset() const { return slices * sizeof(std::uint64_t); }',
     'std::size_t ReportOffset() const { return 0; }', logical),
    ('cursor-not-advanced', 'cursor = position;', '/* cursor not advanced */', logical),
    ('tail-lost', 'packet->reports = std::move(tail_reports);',
     'packet->reports = std::move(tail_reports); if (packet->reports.empty()) packet->spans.clear();', tail),
    ('tail-counted-twice', 'packet->spans = std::move(tail);', 'packet->spans = tail;', tail),
    ('cpu-raw-without-carry', 'if (packet.epoch != epoch)', 'if (true)', tail),
    ('reset-affects-old-epoch', '++epoch;', '/* no new epoch */', epoch),
    ('free-before-cpu-consumer', 'cpu_done.load(std::memory_order_acquire)', 'true', retire),
    ('free-before-gpu-consumer', 'gpu_done.load(std::memory_order_acquire)', 'true', retire),
    ('free-before-publication', 'published.load(std::memory_order_acquire)', 'true', retire),
    ('recycled-generation-accepted', 'span.generation != generation', 'false',
     'Sample generation mismatch is an explicit refusal'),
    ('cap-resets-total', '        pause();\n        checkpoint();', '        pause();\n        ledger.Reset();',
     'Sample pressure progresses without reports and across many epochs'),
    ('no-commit-before-wait', '    commit();', '    /* commit omitted */', budget),
    ('wait-before-commit', '    commit();\n    wait(*last);', '    wait(*last);\n    commit();', budget),
    ('packet-budget-not-drained', 'void Prepare(Ledger& ledger, Pause&& pause, Checkpoint&& checkpoint, Drain&& drain) {\n    ledger.Retire();\n    if (ledger.InFlight() == MaxPackets) drain();',
     'void Prepare(Ledger& ledger, Pause&& pause, Checkpoint&& checkpoint, Drain&& drain) {\n    ledger.Retire();\n    if (false) drain();', budget),
    # 7.5-B7: the report's place is reserved before it is accepted.
    ('report-no-drain-at-full-ring', '    if (ledger.InFlight() == MaxPackets) drain();\n    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {\n        checkpoint();',
     '    if (false) drain();\n    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {\n        checkpoint();', reserve),
    ('report-list-seal-leaves-ring-full', '        checkpoint();\n        if (ledger.InFlight() == MaxPackets) drain();\n    }\n}',
     '        checkpoint();\n    }\n}', lastslot),
    ('reset-not-drained', '    if (!ledger.TailHasReport()) return;\n    if (ledger.InFlight() == MaxPackets) drain();',
     '    if (!ledger.TailHasReport()) return;\n    if (false) drain();', d11),
    # Inventory 7.5.29: the 64-slot ring and its mask.
    ('drain-with-ring-at-63', 'void Prepare(Ledger& ledger, Pause&& pause, Checkpoint&& checkpoint, Drain&& drain) {\n    ledger.Retire();\n    if (ledger.InFlight() == MaxPackets) drain();',
     'void Prepare(Ledger& ledger, Pause&& pause, Checkpoint&& checkpoint, Drain&& drain) {\n    ledger.Retire();\n    if (ledger.InFlight() == MaxPackets - 1) drain();', budget),
    ('slot-mask-not-marked-at-seal', '        used |= std::uint64_t{1} << buffer;\n', '        /* slot not marked */\n', slots),
    ('slot-mask-not-released', '            used &= ~(std::uint64_t{1} << packets.front()->buffer);\n', '            /* slot kept */\n', slots),
    # Inventory 7.5.32: the report takes its place in a packet when something seals the tail.
    ('sync-seals-every-tail', '    if (!ledger.TailHasReport()) return;\n    if (ledger.InFlight() >= MaxPackets) {',
     '    if (false) return;\n    if (ledger.InFlight() >= MaxPackets) {', syncseal),
    ('sync-seals-into-full-ring', '    if (ledger.InFlight() >= MaxPackets) {\n        throw', '    if (false) {\n        throw', syncseal),
    ('sync-skips-the-seal-in-silence', '        throw std::logic_error("sample tail holds a report with the packet ring full (7.5-B7 invariant)");',
     '        return;', syncseal),
    ('report-open-not-sync-pending',
     'inline bool SyncPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || ledger.TailHasReport();',
     'inline bool SyncPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || false;', syncseal),
    ('report-open-not-flush-pending',
     'inline bool FlushPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || ledger.TailHasReport();',
     'inline bool FlushPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || false;', syncseal),
    ('reset-erases-reports', '    if (!ledger.TailHasReport()) return;\n    if (ledger.InFlight() == MaxPackets) drain();',
     '    return;\n    if (ledger.InFlight() == MaxPackets) drain();', resetcase),
    ('reset-keeps-carry', '            epoch = packet.epoch;\n            total = 0;', '            epoch = packet.epoch;', zerocase),
    ('reset-seals-twice-after-drain', '    if (ledger.TailHasReport()) checkpoint();', '    checkpoint();', d11),
    ('report-does-not-end-the-slice', '    pause();\n    ledger.Retire();\n    if (ledger.InFlight() == MaxPackets) drain();\n    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {',
     '    ledger.Retire();\n    if (ledger.InFlight() == MaxPackets) drain();\n    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {', endslice),
    ('report-budget-ignored', '    '+'if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {\n        checkpoint();',
     '    if (ledger.TailCrosses(address, width)) {\n        checkpoint();', budgetreport),
    ('report-write-overlap-kept', '            result[it->second].write = false;', '            (void)it;', writes),
    ('report-write-skip-ignored', '        if (skip(report)) continue;', '        (void)skip;', writes),
    # 7.5-B8: a packet never carries two destination regions that cross.
    ('cross-tested-by-start-address-only', '        return address < other_address + other_width && other_address < address + width;',
     '        return address == other_address;', crossing),
    ('cross-width-fixed-at-8', '        return address < other_address + other_width && other_address < address + width;',
     '        return address < other_address + 8 && other_address < address + 8;', crossing),
    ('cross-treats-identical-as-crossing', 'if (report.Overlaps(address, width) && !report.SameRegion(address, width)) return true;',
     'if (report.Overlaps(address, width)) return true;', crossing),
    ('cross-decision-before-the-drain',
     '    if (ledger.InFlight() == MaxPackets) drain();\n    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {',
     '    const bool seal_first = ledger.ReportsFull() || ledger.TailCrosses(address, width);\n    if (ledger.InFlight() == MaxPackets) drain();\n    if (seal_first) {', crossdrain),
    ('cross-not-sealed', '    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {',
     '    if (ledger.ReportsFull()) {', crossing),
    ('sync-dedupe-ignores-width', 'latest.try_emplace({report.address, report.width}, result.size())',
     'latest.try_emplace({report.address, std::size_t{0}}, result.size())', writes),
    # 7.5-B10: the width of the host write follows the report.
    ('report-width-always-8', 'constexpr std::size_t ReportWidth(bool has_timestamp) { return has_timestamp ? 8 : 4; }',
     'constexpr std::size_t ReportWidth(bool has_timestamp) { return 8; }', width),
    ('report-width-always-4', 'constexpr std::size_t ReportWidth(bool has_timestamp) { return has_timestamp ? 8 : 4; }',
     'constexpr std::size_t ReportWidth(bool has_timestamp) { return 4; }', width),
    ('report-width-inverted', 'constexpr std::size_t ReportWidth(bool has_timestamp) { return has_timestamp ? 8 : 4; }',
     'constexpr std::size_t ReportWidth(bool has_timestamp) { return has_timestamp ? 4 : 8; }', width),
    # Inventory 7.5.47: a Reset after a report is a zeroing step of the packet.
    ('zeroing-takes-no-step', '        last_is_zeroing = true;\n        ++slices;', '        last_is_zeroing = true;', zerocase),
    ('zeroing-bit-not-set', '        tail_zero[slices / 32] |= std::uint32_t{1} << (slices % 32);\n', '        (void)tail_zero;\n', zerocase),
    ('zeroing-not-applied-by-the-total', '                total = 0;\n                ++done;\n                flush_segment();', '                ++done;\n                flush_segment();', zerocase),
    ('zeroing-report-not-emitted', '                total = 0;\n                ++done;\n                flush_segment();', '                total = 0;\n                ++done;', zerocase),
    ('carry-out-before-the-zeroing', '        skip_zeroings();\n        if (done != packet.count)', '        if (done != packet.count)', zerocase),
    ('zeroing-mask-not-cleared-at-seal', '        packet->zero = tail_zero;\n        tail_zero = {};', '        packet->zero = tail_zero;', spancase),
    # The input is packed: a zeroing takes a step but no sample, and does not split a span.
    ('span-split-at-the-zeroing', 'tail.back().first + tail.back().count == slot) {',
     'tail.back().first + tail.back().count == slot &&\n            tail.back().offset + tail.back().count == slices) {', spancase),
    ('span-offset-counts-the-zeroings', 'tail.push_back({bank, generation, slot, 1, samples});',
     'tail.push_back({bank, generation, slot, 1, slices});', spancase),
    ('zeroing-flag-not-cleared-by-a-slice', '        active = true;\n        last_is_zeroing = false;', '        active = true;', discardcase),
    ('zeroing-flag-never-set', '        last_is_zeroing = true;\n        ++slices;', '        ++slices;', discardcase),
    ('reset-without-a-report-zeroes', '    if (!ledger.TailHasReport()) return ResetOutcome::Discard;', '    if (false) return ResetOutcome::Discard;', discardcase),
    ('repeated-reset-spends-a-step', '    if (ledger.LastStepIsZeroing()) return ResetOutcome::AlreadyZero;\n', '', discardcase),
    ('reset-seals-instead-of-zeroing', '    if (ledger.Slices() < MaxSlices) {\n        ledger.AddZeroing();', '    if (false) {\n        ledger.AddZeroing();', zerocase),
    ('reset-zeroes-past-the-budget', '    if (ledger.Slices() < MaxSlices) {\n        ledger.AddZeroing();', '    if (true) {\n        ledger.AddZeroing();', resetcase),
    ('zeroing-seals-too', '        ledger.AddZeroing();\n        return ResetOutcome::Zeroed;', '        ledger.AddZeroing();\n        checkpoint();\n        return ResetOutcome::Zeroed;', inflightcase),
    ('slot-freed-before-publication', '    void Retire() {\n',
     '    void Retire() {\n        for (const auto& p : packets) {\n'
     '            if (p->cpu_done.load() && p->gpu_done.load()) used &= ~(std::uint64_t{1} << p->buffer);\n        }\n', slots),
    # query_copy_wait: which copies of a packet wait, and that they cover every sample once.
    ('copy-auto-inverted', 'return amd_driver ? CopyWait::Last : CopyWait::Every;', 'return amd_driver ? CopyWait::Every : CopyWait::Last;', copycase),
    ('copy-waits-on-the-oldest-span', '    const std::size_t last = spans.size() - 1;\n', '    const std::size_t last = 0;\n', copycase),
    ('copy-waited-offset-of-the-span', 'newest.offset + newest.count - 1, true};', 'newest.offset, true};', copycase),
    ('copy-newest-copied-twice', 'const std::size_t count = i == last ? spans[i].count - 1 : spans[i].count;',
     'const std::size_t count = spans[i].count;', copycase),
    ('copy-rest-keeps-the-wait', 'if (count != 0) plan.rest.push_back({i, spans[i].first, count, spans[i].offset, false});',
     'if (count != 0) plan.rest.push_back({i, spans[i].first, count, spans[i].offset, true});', copycase),
    ('copy-every-without-the-wait', 'plan.rest.push_back({i, spans[i].first, spans[i].count, spans[i].offset, true});',
     'plan.rest.push_back({i, spans[i].first, spans[i].count, spans[i].offset, false});', copycase),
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
    # 7.5.32 replaced "no synchronization seals" by "seals only a tail with a report".
    'sync-seals-open-tail': ('    if (!ledger.TailHasReport()) return;\n    if (ledger.InFlight() >= MaxPackets) {',
                             '    if (!ledger.Slices() && !ledger.TailHasReport()) return;\n    if (ledger.InFlight() >= MaxPackets) {'),
    # 7.5-B7: with the ring full a report drains first (PrepareReport) and a wait for idle never meets it unsealed.
    'report-no-drain-at-full-ring': ('    if (ledger.InFlight() == MaxPackets) drain();\n    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {\n        checkpoint();',
                                     '    if (false) drain();\n    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {\n        checkpoint();'),
    'open-tail-counts-as-pending-sync': (
        'inline bool SyncPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || ledger.TailHasReport();',
        'inline bool SyncPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || ledger.Slices() != 0;'),
    'open-report-not-sync-pending': (
        'inline bool SyncPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || ledger.TailHasReport();',
        'inline bool SyncPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || false;'),
    'open-report-not-flush-pending': (
        'inline bool FlushPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || ledger.TailHasReport();',
        'inline bool FlushPending(const Ledger& ledger, bool packets_pending) {\n    return packets_pending || false;'),
}
sync_result = header_mutants.main(
    ROOT, HEADER, 'video_core/query_cache/sample_segments.h',
    ROOT / 'tools/query-segments-harness/progress.cpp', '[query-segments-progress]',
    SYNC_MUTATIONS, OUT / 'sync-tail', 'synchronization and the open tail', [],
    warnings=['-Wall', '-Wextra', '-Wno-unused-parameter'], compile_args=['-O2'],
    extra_includes=[ROOT / 'tools/query-publication-harness/stub'])
if sync_result:
    raise SystemExit(sync_result)

# Inventory 7.5.40 part 2 and 7.5-D13: the recording of the copies of query values. The header is mutated on a copy and the
# [query-segments-copy] cases run against it, with the fake command recorder of the test.
COPY_MUTATIONS = {
    'copy-barrier-removed': ('        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,\n                               QUERY_VALUE_COPY_BARRIER);\n', ''),
    'copy-barrier-reads-instead-of-writes': ('    .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,\n};', '    .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,\n};'),
    'copy-barrier-source-is-a-read': ('    .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,', '    .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,'),
    'copy-barrier-wrong-stage': ('        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,', '        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,'),
    'copy-barrier-only-before-the-first': ('        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,\n                               QUERY_VALUE_COPY_BARRIER);\n',
                                           '        if (i == 0) cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,\n                               QUERY_VALUE_COPY_BARRIER);\n'),
    'copy-barrier-after-the-copy': ('        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,\n                               QUERY_VALUE_COPY_BARRIER);\n        cmdbuf.CopyBuffer(src_buffer, destinations[i].first, copies[i]);\n',
                                    '        cmdbuf.CopyBuffer(src_buffer, destinations[i].first, copies[i]);\n        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,\n                               QUERY_VALUE_COPY_BARRIER);\n'),
    'copy-last-destination-dropped': ('    const std::size_t size = destinations.size();', '    const std::size_t size = destinations.size() > 1 ? destinations.size() - 1 : destinations.size();'),
}
copy_result = header_mutants.main(
    ROOT, ROOT / 'src/video_core/renderer_vulkan/query_value_copy.h', 'video_core/renderer_vulkan/query_value_copy.h',
    SOURCE, '[query-segments-copy]', COPY_MUTATIONS, OUT / 'copy', 'query value copies', [],
    warnings=['-Wall', '-Wextra', '-Wno-unused-parameter'], compile_args=['-O2'])
if copy_result:
    raise SystemExit(copy_result)

shader = ROOT / 'src/video_core/host_shaders/queries_segment_sum.comp'
gpu_binary = OUT.parent / 'gpu'
if not gpu_binary.is_file():
    raise RuntimeError('run gpu.sh before mutants.py (real Vulkan reducer test required)')
gpu_case = 'Sample GPU snapshots survive tail empty reports and delayed reset'
gpu_entry_case = 'Sample production GPU reducer agrees across partitions and ring reuse'
gpu_mask_case = 'Sample GPU zeroing mask bits at the word boundaries'
gpu_table_case = 'Sample GPU zeroing steps give each report its own entry in the table of 7.5.47'
shader_source = shader.read_text()
GPU_MUTATIONS = [
    ('gpu-raw-without-carry', ': carry;', ': uvec2(0u);', gpu_case),
    # 7.5.32: the entries of the snapshot a report reads.
    ('gpu-entry-not-written', '    values[0] = entry;\n', '\n', gpu_entry_case),
    ('gpu-prefix-without-entry', '    uvec2 total = entry;', '    uvec2 total = uvec2(0u);', gpu_entry_case),
    ('gpu-low-word-overflow-lost', 'uint(low < total.x)', '0u', gpu_case),
    ('gpu-reset-ignored', 'reset_epoch != 0u', 'false', gpu_case),
    # Inventory 7.5.47 and 7.5-D19: the zeroing mask in the push constants.
    ('gpu-zero-mask-ignored', 'if (((zero_mask[i >> 5u] >> (i & 31u)) & 1u) != 0u) {', 'if (false) {', gpu_mask_case),
    ('gpu-zero-bit-shifted-by-one', '(i & 31u)', '((i + 1u) & 31u)', gpu_mask_case),
    ('gpu-zero-word-index-wrong', 'zero_mask[i >> 5u]', 'zero_mask[i >> 6u]', gpu_mask_case),
    ('gpu-input-indexed-by-step', 'uvec2 value = samples[next_sample++];', 'uvec2 value = samples[i];', gpu_table_case),
    ('gpu-zero-keeps-the-total', '            total = uvec2(0u);\n        } else {', '            total = total;\n        } else {', gpu_table_case),
]
for name, old, new, case in GPU_MUTATIONS:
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
    check(gpu_binary, name, case, env)
# The serialization of the push constants is the header's MakeReducerParams, which the production pass and gpu.cpp both call:
# the GPU test is rebuilt against a mutated copy of the header and runs the production shader.
PARAM_MUTATIONS = [
    ('params-count-and-epoch-swapped', 'return {static_cast<std::uint32_t>(packet.count), reset_epoch ? 1U : 0U, packet.zero};',
     'return {reset_epoch ? 1U : 0U, static_cast<std::uint32_t>(packet.count), packet.zero};', gpu_mask_case),
    ('params-mask-words-reversed', 'return {static_cast<std::uint32_t>(packet.count), reset_epoch ? 1U : 0U, packet.zero};',
     'auto zero = packet.zero; std::reverse(zero.begin(), zero.end());\n    return {static_cast<std::uint32_t>(packet.count), reset_epoch ? 1U : 0U, zero};', gpu_mask_case),
    ('params-mask-dropped', 'return {static_cast<std::uint32_t>(packet.count), reset_epoch ? 1U : 0U, packet.zero};',
     'return {static_cast<std::uint32_t>(packet.count), reset_epoch ? 1U : 0U, {}};', gpu_table_case),
]
for name, old, new, case in PARAM_MUTATIONS:
    if old not in original:
        raise RuntimeError(f'{name}: mutation target absent')
    folder = OUT / name
    target = folder / 'video_core/query_cache/sample_segments.h'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text('#include <algorithm>\n' + original.replace(old, new, 1))
    binary = folder / 'gpu'
    binary.unlink(missing_ok=True)
    with (folder / 'build.log').open('w') as log:
        subprocess.run([CXX, '-std=c++20', '-O2', '-I', str(folder), '-I', str(ROOT / 'src'),
                        str(ROOT / 'tools/query-segments-harness/gpu.cpp'), '-lCatch2Main', '-lCatch2', '-l:libvulkan.so.1',
                        '-o', str(binary)], check=True, stdout=log, stderr=subprocess.STDOUT)
    check(binary, name, case, dict(ENV, QUERY_SEGMENTS_SPV=str(OUT.parent / 'segment.spv')))
print(f'{len(mutations) + 1 + len(SYNC_MUTATIONS) + len(COPY_MUTATIONS) + len(GPU_MUTATIONS) + len(PARAM_MUTATIONS)} mutations killed by normal assertions', flush=True)
