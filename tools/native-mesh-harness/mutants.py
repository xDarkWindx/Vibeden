#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutations of the task and mesh emission (S15.44 tests, S15.48): each one edits a real source in place, rebuilds
# through run.sh (only the touched objects), runs [native-mesh-spirv] and restores the file. A mutation counts as killed
# only when a case fails by an assertion (a "REQUIRE" or "CHECK" failure in the output), never by an exception or a
# build error; the control (no mutation) must pass. Same environment variables as run.sh (NATIVE_MESH_SIRIT, ...).
import os
import pathlib
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parents[2]
spirv = root / 'src/shader_recompiler/backend/spirv'
MUTANTS = {
    'no pruning (P1)': (spirv / 'spirv_emit_context.cpp',
                        '            if (!consumer[attribute]) {\n                return {};\n            }\n            const u32 index',
                        '            const u32 index'),
    'PrimitiveId out of the rule (S15-B5)': (spirv / 'spirv_emit_context.cpp',
                        '            case IR::Attribute::PrimitiveId:\n                if (!consumer[attribute]) {',
                        '            case IR::Attribute::PrimitiveId:\n                if (true) {'),
    'clamp on constant addresses (P2)': (spirv / 'emit_spirv_mesh.cpp',
                        '    if (address.IsImmediate()) {\n        u32 index{address.U32() >> shift};',
                        '    if (false) {\n        u32 index{address.U32() >> shift};'),
    'constant past the region not clamped (S15-D20)': (spirv / 'emit_spirv_mesh.cpp',
                        '            ++ctx.mesh_constant_clamps;\n            index = count - 1;',
                        '            ++ctx.mesh_constant_clamps;'),
    'generic locations not counted (S15-B6)': (spirv / 'spirv_emit_context.cpp',
                        '                ++(per_primitive ? mesh_primitive_locations : mesh_vertex_locations);\n', ''),
    'task launch not clamped (S15-D29)': (spirv / 'emit_spirv_mesh.cpp',
                        'if (ctx.runtime_info.mesh_max_task_launch != 0) {', 'if (false) {'),
    'load for the workgroup index (P3)': (spirv / 'emit_spirv_mesh.cpp',
                        '        if (address.U32() == 0) {\n            return WorkgroupX(ctx);\n        }',
                        ''),
    'task ends in OpReturn': (spirv / 'emit_spirv.cpp',
                        'code.erase(code.begin() + offset, code.begin() + offset + 7);',
                        'code.erase(code.begin() + offset, code.begin() + offset + 6);'),
    'fragment without PerPrimitiveEXT': (spirv / 'spirv_emit_context.cpp',
                        '            Decorate(id, spv::Decoration::PerPrimitiveEXT);\n            if (is_integer) {',
                        '            if (is_integer) {'),
    'task and mesh lane emitted without subgroups (S15.74)': (spirv / 'emit_spirv_warp.cpp',
                        "    if (!supported && (ctx.stage == Stage::Task || ctx.stage == Stage::Mesh)) {",
                        "    if (false) {"),
    'task and mesh without a stage name (S15.58 item 1)': (spirv / 'spirv_emit_context.cpp',
                        '        return "ms"; // the names of the reference',
                        '        break; // the names of the reference'),
}


def run():
    env = dict(os.environ)
    env.pop('NATIVE_MESH_BASE', None)
    env.pop('SPIRV_VAL', None)
    result = subprocess.run(['sh', str(root / 'tools/native-mesh-harness/run.sh')], env=env, capture_output=True,
                            text=True)
    return result.returncode, result.stdout + result.stderr


def main():
    code, output = run()
    if code != 0 or 'All tests passed' not in output:
        print(output[-3000:])
        print('control: FAILED (the unmutated build must pass)')
        return 1
    print('control: passes')
    survivors = 0
    for name, (path, old, new) in MUTANTS.items():
        text = path.read_text()
        if text.count(old) != 1:
            print(f'{name}: pattern not found once in {path.name}')
            return 1
        try:
            path.write_text(text.replace(old, new))
            code, output = run()
        finally:
            path.write_text(text)
        by_assertion = 'FAILED:' in output and ('REQUIRE' in output or 'CHECK' in output) and 'with expansion' in output
        if code != 0 and by_assertion:
            print(f'{name}: killed by assertion')
        else:
            survivors += 1
            print(f'{name}: SURVIVED (exit {code})')
            print(output[-2000:])
    run()  # rebuild the restored sources
    print(f'{len(MUTANTS) - survivors} of {len(MUTANTS)} killed')
    return 1 if survivors else 0


sys.exit(main())
