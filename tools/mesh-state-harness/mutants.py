#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutations of src/video_core/mesh_state.h and mesh_draw.h (S15.37 S15-B4, S15-D15): each one is compiled from a copy of the headers with
# the real cases; it counts as killed only when a case fails by an assertion. The control must pass.
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[2]
HEADERS = {'mesh_state.h': root / 'src/video_core/mesh_state.h', 'mesh_draw.h': root / 'src/video_core/mesh_draw.h',
           'mesh_stats.h': root / 'src/video_core/mesh_stats.h'}
CASES = [str(root / 'src/tests/video_core/mesh_state.cpp'), str(root / 'src/tests/video_core/mesh_draw.cpp'),
         str(root / 'src/tests/video_core/mesh_stats.cpp')]
MUTANTS = {
    'header out of the hash': ('mesh_state.h', 'std::array<std::uint32_t, 5 + HeaderWords> words{', 'std::array<std::uint32_t, 5> words{'),
    'has_header out of the hash': ('mesh_state.h', 'has_header ? 1U : 0U}', '0U}'),
    'refresh compares only the presence': ('mesh_state.h', '|| (has_header && last.header != header)', ''),
    'stage out of the program hash': ('mesh_state.h', 'task ? 0x9e3779b97f4a7c15ULL', 'true ? 0x9e3779b97f4a7c15ULL'),
    'groups truncated instead of refused': ('mesh_draw.h', 'if (draw.groups > limit) {', 'if (false) {'),
    'task count limit for every draw': ('mesh_draw.h', 'draw.has_task ? limits.max_task_workgroup_count',
                                        'true ? limits.max_task_workgroup_count'),
    'shared memory unchecked': ('mesh_draw.h', 'if (program.workgroup_bytes > limits.max_mesh_shared_memory_size) {',
                                'if (false) {'),
    'AMD driver accepted': ('mesh_draw.h', 'if (limits.amd_driver) {', 'if (false) {'),
    'task combined limit unchecked': ('mesh_draw.h', 'limits.max_task_payload_and_shared_memory_size) {',
                                      'limits.max_task_payload_and_shared_memory_size && false) {'),
    'mesh payload out of the mesh combined limit': ('mesh_draw.h',
        'if (std::uint64_t{program.payload_bytes} + program.workgroup_bytes >\n            limits.max_mesh_payload_and_shared_memory_size) {',
        'if (std::uint64_t{0} + program.workgroup_bytes >\n            limits.max_mesh_payload_and_shared_memory_size) {'),
    'output granularity ignored': ('mesh_draw.h', 'return (value + granularity - 1) / granularity * granularity;',
                                   'return value;'),
    'payload and output unchecked': ('mesh_draw.h', 'if (program.payload_bytes + output > limits.max_mesh_payload_and_output_memory_size) {',
                                     'if (false) {'),
    'mesh groups through the quad conversion': ('mesh_draw.h',
        '.groups = regs.indexed ? regs.index_count : regs.vertex_count,',
        '.groups = (regs.indexed ? regs.index_count : regs.vertex_count) * (regs.quad_topology ? 6 : 4) / 4,'),
    'mesh first folded into an index buffer': ('mesh_draw.h',
        '.first_nonzero = (regs.indexed ? regs.index_first : regs.vertex_first) != 0,',
        '.first_nonzero = !regs.quad_topology && (regs.indexed ? regs.index_first : regs.vertex_first) != 0,'),
    'quad topology not counted': ('mesh_stats.h', 'if (launch.quad_topology) {', 'if (false) {'),
    'report keeps the counts': ('mesh_stats.h', 'return counter.exchange(0, std::memory_order_relaxed);',
                                'return counter.load(std::memory_order_relaxed);'),
    'task and mesh out of the subgroup stages (S15.74)': ('mesh_draw.h',
        "return ((vk_supported_stages & VkTaskStage) != 0 ? 1U << TaskStageNumber : 0U) |\n"
        "           ((vk_supported_stages & VkMeshStage) != 0 ? 1U << MeshStageNumber : 0U);",
        'return 0U * vk_supported_stages;'),
    'mesh stage bit taken for the task one (S15.74)': ('mesh_draw.h',
        '((vk_supported_stages & VkMeshStage) != 0 ? 1U << MeshStageNumber : 0U);',
        '((vk_supported_stages & VkTaskStage) != 0 ? 1U << MeshStageNumber : 0U);'),
    'no subgroups not refused (S15.74)': ('mesh_draw.h',
        'if ((limits.subgroup_stages & (program.task ? VkTaskStage : VkMeshStage)) == 0) {', 'if (false) {'),
    'subgroup refusal looks at the task stage only (S15.74)': ('mesh_draw.h',
        'if ((limits.subgroup_stages & (program.task ? VkTaskStage : VkMeshStage)) == 0) {',
        'if ((limits.subgroup_stages & VkTaskStage) == 0) {'),
    'refused pipeline counted as built': ('mesh_stats.h', 'if (refusal == MeshDraw::PipelineRefusal::None) {',
                                          'if (true) {'),
}


def build_and_run(texts, work):
    inc = work / 'src/video_core'
    inc.mkdir(parents=True, exist_ok=True)
    for name, text in texts.items():
        (inc / name).write_text(text)
    binary = work / 'cases'
    compile = subprocess.run(['g++', '-std=c++20', '-O1', '-I', str(work / 'src'), *CASES, '-lCatch2Main',
                              '-lCatch2', '-o', str(binary)], capture_output=True, text=True)
    if compile.returncode != 0:
        return None, compile.stderr
    result = subprocess.run([str(binary), '[mesh-state]'], capture_output=True, text=True)
    return result.returncode, result.stdout + result.stderr


def main():
    texts = {name: path.read_text() for name, path in HEADERS.items()}
    with tempfile.TemporaryDirectory() as tmp:
        work = pathlib.Path(tmp)
        code, output = build_and_run(texts, work)
        if code != 0:
            print(output[-2000:])
            print('control: FAILED')
            return 1
        print('control: passes')
        survivors = 0
        for name, (file, old, new) in MUTANTS.items():
            text = texts[file]
            if text.count(old) != 1:
                print(f'{name}: pattern not found once')
                return 1
            # The hash mutation shrinks the array: the memcpy past it would be a build-time or UB error, so the header
            # words are dropped from the copy too.
            mutated = text.replace(old, new)
            if name == 'header out of the hash':
                mutated = mutated.replace('std::memcpy(words.data() + 5, header.data(), sizeof(header));', '')
            code, output = build_and_run({**texts, file: mutated}, work)
            killed = code not in (None, 0) and 'with expansion' in output
            print(f'{name}: {"killed by assertion" if killed else "SURVIVED"}')
            survivors += 0 if killed else 1
        print(f'{len(MUTANTS) - survivors} of {len(MUTANTS)} killed')
        return 1 if survivors else 0


sys.exit(main())
