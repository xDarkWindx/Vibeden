# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the index program evaluator (docs/native-shader-gaps.md S13.28) on the shared assertion-only executor:
shader_recompiler/index_program.h is mutated on a copy and the [buffer-texture-index] cases of native_shader.cpp run
against it, one case at a time, linked with the IR objects of ir_suite.sh.

Usage: python3 index_program_mutants.py [mutation-name...]   (builds the IR objects through ir_suite.sh first)"""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'tools/common'))
import header_mutants  # noqa: E402
IR = Path(os.environ.get('NATIVE_IR_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-ir'))
OUT = Path(os.environ.get('NATIVE_INDEX_PROGRAM_MUTANTS_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-index-program-mutants'))
HEADER_REL = 'shader_recompiler/index_program.h'
SPEC = '[buffer-texture-index]'

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    'shift-by-the-width-defined': ('                if (b >= 32) {\n                    return std::nullopt;\n                }', '                if (false) {\n                    return std::nullopt;\n                }'),
    'bit-field-past-the-word-defined': ('            if (u64{offset} + u64{count} > 32) {\n                return std::nullopt;', '            if (false) {\n                return std::nullopt;'),
    'signed-bit-field-empty-defined': ('            if (back_shift > 32 || back_shift == 0 || count == 0) {', '            if (back_shift > 32) {'),
    'signed-bit-field-past-the-word-defined': ('            if (back_shift > 32 || back_shift == 0 || count == 0) {', '            if (back_shift == 0 || count == 0) {'),
    'select-arms-swapped': ('push(condition != 0 ? true_value : false_value);', 'push(condition != 0 ? false_value : true_value);'),
    'sub-as-add': ('case IndexOp::Sub: push(a - b); break;', 'case IndexOp::Sub: push(a + b); break;'),
    'sub-operands-swapped': ('case IndexOp::Sub: push(a - b); break;', 'case IndexOp::Sub: push(b - a); break;'),
    'signed-compare-as-unsigned': ('case IndexOp::SLt: push(sa < sb); break;', 'case IndexOp::SLt: push(a < b); break;'),
    'arithmetic-shift-as-logical': ('static_cast<u32>(sa >> b));', 'a >> b);'),
    'cbuf-offset-ignored': ('push(read_cbuf(index, offset));', 'push(read_cbuf(index, 0));'),
    'dynamic-cbuf-index-ignored': ('push(read_cbuf(index, pop() & ~3U));', 'pop(); push(read_cbuf(index, 0x40));'),
    # S13.33, S13c-B1: the word the shader reads is the aligned one.
    'dynamic-cbuf-offset-not-aligned': ('push(read_cbuf(index, pop() & ~3U));', 'push(read_cbuf(index, pop()));'),
    'dynamic-cbuf-offset-aligned-to-8': ('push(read_cbuf(index, pop() & ~3U));', 'push(read_cbuf(index, pop() & ~7U));'),
    'leftover-value-accepted': ('if (failed || size != 1) {', 'if (failed || size == 0) {'),
    'unknown-operation-accepted': ('            failed = true; // an operation code this evaluator does not know', '            break;'),
    'missing-operand-accepted': ('            if (pc >= code.size()) {\n                failed = true;\n                return 0;\n            }', '            if (pc >= code.size()) {\n                return 0;\n            }'),
    'underflow-accepted': ('        if (size == 0) {\n            failed = true;\n            return 0;\n        }', '        if (size == 0) {\n            return 0;\n        }'),
    'minimum-as-maximum': ('case IndexOp::UMin: push(a < b ? a : b); break;', 'case IndexOp::UMin: push(a > b ? a : b); break;'),
    'negation-dropped': ('case IndexOp::Neg: push(0U - pop()); break;', 'case IndexOp::Neg: push(pop()); break;'),
}

if __name__ == '__main__':
    build = subprocess.run(['sh', str(HERE / 'ir_suite.sh')], env={**os.environ, 'NATIVE_IR_BUILD_ONLY': '1'})
    if build.returncode:
        print('EXECUTOR ERROR: the IR objects do not build; no mutation result is valid', file=sys.stderr)
        raise SystemExit(2)
    objects = sorted(str(p) for p in (IR / 'obj').glob('*.o'))
    if not objects:
        print('EXECUTOR ERROR: the IR objects are not where expected', file=sys.stderr)
        raise SystemExit(2)
    argv = sys.argv[1:]
    unknown = set(argv) - set(MUTATIONS)
    if unknown:
        print('unknown mutation: ' + ', '.join(sorted(unknown)), file=sys.stderr)
        raise SystemExit(2)
    raise SystemExit(header_mutants.main(
        ROOT, ROOT / 'src' / HEADER_REL, HEADER_REL, ROOT / 'src/tests/video_core/native_shader.cpp', SPEC, MUTATIONS, OUT,
        'index program mutants', argv, warnings=['-w', '-DFMT_HEADER_ONLY'],
        extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
        link_args=[*objects, '-Wl,--unresolved-symbols=ignore-all']))
