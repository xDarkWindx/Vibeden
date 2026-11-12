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
    'shift-by-the-width-defined': ('                if (b >= 32) {', '                if (false) {'),
    'bit-field-past-the-word-defined': ('!base.defined || u64{offset.word} + u64{count.word} > 32) {', '!base.defined) {'),
    'signed-bit-field-empty-defined': ('!base.defined || back_shift > 32 || back_shift == 0 || count.word == 0) {', '!base.defined || back_shift > 32) {'),
    'signed-bit-field-past-the-word-defined': ('!base.defined || back_shift > 32 || back_shift == 0 || count.word == 0) {', '!base.defined || back_shift == 0 || count.word == 0) {'),
    'select-arms-swapped': ('condition.word != 0 ? true_value : false_value);', 'condition.word != 0 ? false_value : true_value);'),
    'sub-as-add': ('case IndexOp::Sub: push(a - b); break;', 'case IndexOp::Sub: push(a + b); break;'),
    'sub-operands-swapped': ('case IndexOp::Sub: push(a - b); break;', 'case IndexOp::Sub: push(b - a); break;'),
    'signed-compare-as-unsigned': ('case IndexOp::SLt: push(sa < sb); break;', 'case IndexOp::SLt: push(a < b); break;'),
    'arithmetic-shift-as-logical': (': static_cast<u32>(sa >> b));', ': a >> b);'),
    'cbuf-offset-ignored': ('push_value({read_cbuf(index, offset), true});', 'push_value({read_cbuf(index, 0), true});'),
    'dynamic-cbuf-index-ignored': ('Value{read_cbuf(index, offset.word & ~3U), true}', 'Value{read_cbuf(index, 0x40), true}'),
    # S13.33, S13c-B1: the word the shader reads is the aligned one.
    'dynamic-cbuf-offset-not-aligned': ('Value{read_cbuf(index, offset.word & ~3U), true}', 'Value{read_cbuf(index, offset.word), true}'),
    'dynamic-cbuf-offset-aligned-to-8': ('Value{read_cbuf(index, offset.word & ~3U), true}', 'Value{read_cbuf(index, offset.word & ~7U), true}'),
    'leftover-value-accepted': ('if (failed || size != 1 || !stack[0].defined) {', 'if (failed || size == 0 || !stack[0].defined) {'),
    'unknown-operation-accepted': ('            failed = true; // an operation code this evaluator does not know', '            break;'),
    # Smell-D21: a constant buffer read whose operands are missing reads nothing.
    'cbuf-read-after-missing-operand': ('            if (failed) {\n                break; // Smell-D21: a missing operand', '            if (false) {\n                break; // Smell-D21: a missing operand'),
    'dynamic-cbuf-read-after-missing-operand': ('            if (failed) {\n                break; // Smell-D21: as for Cbuf', '            if (false) {\n                break; // Smell-D21: as for Cbuf'),
    'missing-operand-accepted': ('            if (pc >= code.size()) {\n                failed = true;\n                return 0;\n            }', '            if (pc >= code.size()) {\n                return 0;\n            }'),
    'underflow-accepted': ('        if (size == 0) {\n            failed = true;\n            return undefined;\n        }', '        if (size == 0) {\n            return Value{0U, true};\n        }'),
    'minimum-as-maximum': ('case IndexOp::UMin: push(a < b ? a : b); break;', 'case IndexOp::UMin: push(a > b ? a : b); break;'),
    'negation-dropped': ('push_value({0U - a.word, a.defined});', 'push_value({a.word, a.defined});'),
    # S13.33, S13c-B2: each value carries whether it is defined; Select passes on the chosen arm and ignores the other.
    'select-undefined-arm-not-chosen-propagates': ('push_value(!condition.defined ? undefined :', 'push_value(!condition.defined || !true_value.defined || !false_value.defined ? undefined :'),
    'select-undefined-false-arm-propagates': ('push_value(!condition.defined ? undefined :', 'push_value(!condition.defined || !false_value.defined ? undefined :'),
    'select-undefined-true-arm-propagates': ('push_value(!condition.defined ? undefined :', 'push_value(!condition.defined || !true_value.defined ? undefined :'),
    'select-undefined-condition-chooses': ('push_value(!condition.defined ? undefined :', 'push_value('),
    'select-chosen-arm-made-defined': ('condition.word != 0 ? true_value : false_value);', 'Value{(condition.word != 0 ? true_value : false_value).word, true});'),
    'undefined-result-accepted': ('if (failed || size != 1 || !stack[0].defined) {', 'if (failed || size != 1) {'),
    'binary-of-undefined-defined': ('            const bool defined = left.defined && right.defined;', '            const bool defined = true;'),
    'binary-ignores-the-left-undefined': ('            const bool defined = left.defined && right.defined;', '            const bool defined = right.defined;'),
    'binary-ignores-the-right-undefined': ('            const bool defined = left.defined && right.defined;', '            const bool defined = left.defined;'),
    'shift-of-undefined-defined': ('push(op == IndexOp::Shl ? a << b : op == IndexOp::Shr ? a >> b : static_cast<u32>(sa >> b));', 'push_value({op == IndexOp::Shl ? a << b : op == IndexOp::Shr ? a >> b : static_cast<u32>(sa >> b), true});'),
    'negation-of-undefined-defined': ('push_value({0U - a.word, a.defined});', 'push_value({0U - a.word, true});'),
    'complement-of-undefined-defined': ('push_value({~a.word, a.defined});', 'push_value({~a.word, true});'),
    'bit-field-of-undefined-defined': ('            if (!count.defined || !offset.defined || !base.defined || u64{offset.word}', '            if (u64{offset.word}'),
    'signed-bit-field-of-undefined-defined': ('            if (!count.defined || !offset.defined || !base.defined || back_shift > 32', '            if (back_shift > 32'),
    'dynamic-cbuf-undefined-offset-read': ('push_value(offset.defined ? Value{read_cbuf(index, offset.word & ~3U), true} : undefined);', 'push_value(Value{read_cbuf(index, offset.word & ~3U), true});'),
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
