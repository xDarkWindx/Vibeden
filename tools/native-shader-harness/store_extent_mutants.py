# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the proven write extent (docs/gpu-contract-inventory.md 7.9.26) on the shared assertion-only
executor: the pure header storage_write_extent.h, and the proof and the join in global_memory_to_storage_buffer_pass.cpp.
Each is mutated on a copy and the [storage-write-extent] and [store-extent] cases of native_shader.cpp run against it,
one case at a time. The pass is a source file: its mutated copy is compiled through pass_unit.cpp and its object from
ir_suite.sh is left out of the link.

Usage: python3 store_extent_mutants.py [mutation-name...]   (builds the IR objects through ir_suite.sh first)"""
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
OUT = Path(os.environ.get('NATIVE_STORE_EXTENT_MUTANTS_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-store-extent-mutants'))
HEADER_REL = 'shader_recompiler/storage_write_extent.h'
PASS_REL = 'shader_recompiler/ir_opt/global_memory_to_storage_buffer_pass.cpp'
PASS_OBJECT = 'src_shader_recompiler_ir_opt_global_memory_to_storage_buffer_pass.cpp.o'
SPEC = '[storage-write-extent],[store-extent]'

# Each pattern must occur exactly once in its file.
HEADER_MUTATIONS = {
    'resolve-group-stride-ignored': ('        if (extent.group_stride[i] == 0) {\n            continue;\n        }', '        if (true) {\n            continue;\n        }'),
    'resolve-group-stride-without-grid': ('if (!grid || !add_product(extent.group_stride[i], u64{(*grid)[i]} - 1)) {',
                                          'if (grid && !add_product(extent.group_stride[i], u64{(*grid)[i]} - 1)) {'),
    'resolve-overflow-unchecked': ('        if (last > ((std::numeric_limits<u64>::max)() - total) / stride) {\n            return false;\n        }', ''),
    'resolve-zero-block-accepted': ('if (block[i] == 0 || (grid && (*grid)[i] == 0)) {', 'if (grid && (*grid)[i] == 0) {'),
    'resolve-zero-grid-accepted': ('if (block[i] == 0 || (grid && (*grid)[i] == 0)) {', 'if (block[i] == 0) {'),
    'resolve-dimension-not-last-id': ('if (!add_product(extent.local_stride[i], u64{block[i]} - 1)) {', 'if (!add_product(extent.local_stride[i], u64{block[i]})) {'),
    'resolve-unbounded-as-zero': ('    if (!extent.bounded) {\n        return std::nullopt;\n    }\n    u64 total', '    u64 total'),
    'resolve-constant-dropped': ('u64 total = extent.const_end;', 'u64 total = 0 * u64{extent.const_end};'),
    'merge-minimum': ('base.const_end = (std::max)(base.const_end, other.const_end);', 'base.const_end = (std::min)(base.const_end, other.const_end);'),
    'merge-minimum-local': ('base.local_stride[i] = (std::max)(base.local_stride[i], other.local_stride[i]);',
                            'base.local_stride[i] = (std::min)(base.local_stride[i], other.local_stride[i]);'),
    'merge-minimum-group': ('base.group_stride[i] = (std::max)(base.group_stride[i], other.group_stride[i]);',
                            'base.group_stride[i] = (std::min)(base.group_stride[i], other.group_stride[i]);'),
    'merge-unknown-other-ignored': ('    if (!base.bounded || !other.bounded) {', '    if (!base.bounded) {'),
    'merge-unknown-base-replaced': ('    if (!base.bounded || !other.bounded) {\n        base = StorageWriteExtent{};\n        return;',
                                    '    if (!base.bounded || !other.bounded) {\n        base = other.bounded ? other : StorageWriteExtent{};\n        return;'),
}
PASS_MUTATIONS = {
    # The three exits of CollectStorageBuffers that leave a write global.
    'global-write-no-low-address-ignored': ('info.global_write_left |= IsGlobalMemoryWrite(inst); // no low address', '(void)0;'),
    'global-write-several-candidates-ignored': ('info.global_write_left |= IsGlobalMemoryWrite(inst); // several candidates', '(void)0;'),
    'global-write-no-pointer-ignored': ('info.global_write_left |= IsGlobalMemoryWrite(inst); // no pointer', '(void)0;'),
    'global-read-counts-as-write': ('info.global_write_left |= IsGlobalMemoryWrite(inst); // no pointer', 'info.global_write_left = true;'),
    'global-write-left-keeps-read-descriptors': ('if (info.global_write_left || info.writes.contains(storage_buffer)) {', 'if (info.writes.contains(storage_buffer)) {'),
    'global-write-left-still-proves': ('if (!native_compute || info.global_write_left) {', 'if (!native_compute) {'),
    # The proof.
    'end-without-width': ('proof.extent.const_end = start + width;', 'proof.extent.const_end = start;'),
    'width-always-four': ('const u32 width{GlobalWriteWidth(store.GetOpcode())};', 'const u32 width{4};'),
    'unproven-store-skipped': ('            proof.extent = StorageWriteExtent{};\n            proof.reason = store.reason;\n            proof.detail = store.detail;\n            continue;', '            continue;'),
    'poisoned-buffer-proven-again': ('        if (proof.reason != StorageWriteProof::NotWritten && proof.reason != StorageWriteProof::Proven) {', '        if (false) {'),
    'second-store-replaces-first': ('            MergeStorageWriteExtent(proof.extent, store.extent);', '            proof.extent = store.extent;'),
    'negative-start-accepted': ('        if (static_cast<s32>(start) < 0) {', '        if (false) {'),
    'add64-immediate-dropped': ('const u32 start{address.constant + static_cast<u32>(low_addr->imm_offset)};', 'const u32 start{address.constant};'),
    'phi-as-zero': ('        default:\n            // Includes Phi: a value that changes along a loop has no single constant and stride.\n            return Unknown(StorageWriteProof::NotAffine, opcode);',
                    '        case IR::Opcode::Phi:\n            return Term{};\n        default:\n            return Unknown(StorageWriteProof::NotAffine, opcode);'),
    'unknown-opcode-as-zero': ('        default:\n            // Includes Phi: a value that changes along a loop has no single constant and stride.\n            return Unknown(StorageWriteProof::NotAffine, opcode);',
                               '        default:\n            return Term{};'),
    'other-cbuf-word-accepted': ('            if (!IsPointerWord(inst)) {\n                return Unknown(StorageWriteProof::NotAffine, opcode);\n            }\n            Term term;\n            term.pointer = 1;',
                                 '            Term term;\n            term.pointer = IsPointerWord(inst) ? 1 : 0;'),
    'pair-high-word-accepted': ('if (vector.IsImmediate() || !element.IsImmediate() || element.U32() != 0) {', 'if (vector.IsImmediate() || !element.IsImmediate()) {'),
    'pointer-twice-accepted': ('        if (address.pointer != 1) {', '        if (address.pointer == 0) {'),
    'workgroup-as-local': ('                term.group[element.U32()] = 1;', '                term.local[element.U32()] = 1;'),
    'id-component-ignored': ('                term.local[element.U32()] = 1;', '                term.local[0] = 1;'),
    'subtraction-of-a-value-accepted': ('            const IR::Value subtrahend{inst.Arg(1).Resolve()};\n            if (!subtrahend.IsImmediate()) {\n                return Unknown(StorageWriteProof::NotAffine, opcode);\n            }\n            Term term{Evaluate(inst.Arg(0), depth + 1)};\n            if (term.reason == StorageWriteProof::Proven) {\n                term.constant -= subtrahend.U32();\n            }',
                                        '            const IR::Value subtrahend{inst.Arg(1).Resolve()};\n            Term term{Evaluate(inst.Arg(0), depth + 1)};\n            if (term.reason == StorageWriteProof::Proven && subtrahend.IsImmediate()) {\n                term.constant -= subtrahend.U32();\n            }'),
    'subtraction-adds': ('                term.constant -= subtrahend.U32();', '                term.constant += subtrahend.U32();'),
    'product-of-values-accepted': ('            if (!lhs.IsImmediate() && !rhs.IsImmediate()) {\n                return Unknown(StorageWriteProof::NotAffine, opcode);\n            }\n            const u32 factor{rhs.IsImmediate() ? rhs.U32() : lhs.U32()};',
                                   '            if (!lhs.IsImmediate() && !rhs.IsImmediate()) {\n                return Evaluate(lhs, depth + 1);\n            }\n            const u32 factor{rhs.IsImmediate() ? rhs.U32() : lhs.U32()};'),
    'negative-factor-accepted': ('            if (static_cast<s32>(factor) < 0) {', '            if (false) {'),
    'factor-not-applied-to-constant': ('        term.constant *= factor;', '        (void)0;'),
    'shift-32-accepted': ('if (!shift.IsImmediate() || shift.U32() >= 32) {', 'if (!shift.IsImmediate()) {'),
    'shift-is-a-factor-of-its-count': ('Multiply(term, u32{1} << shift.U32(), opcode)', 'Multiply(term, shift.U32(), opcode)'),
    'stride-overflow-in-product-unchecked': ('            if (factor != 0 && a > MAX_COEFFICIENT / factor) {\n                return false;\n            }', ''),
    'stride-overflow-in-sum-unchecked': ('            if (a > MAX_COEFFICIENT - b) {\n                return false;\n            }', ''),
    'depth-unlimited': ('        if (depth > MAX_DEPTH) {', '        if (false) {'),
    'nvn-program-analysed': ('const bool native_compute{env.HasNativeRegisterCopies() && program.stage == Stage::Compute};', 'const bool native_compute{program.stage == Stage::Compute};'),
    'graphics-stage-analysed': ('const bool native_compute{env.HasNativeRegisterCopies() && program.stage == Stage::Compute};', 'const bool native_compute{env.HasNativeRegisterCopies()};'),
    'descriptor-without-extent': ('            .write_extent = proof.extent,', '            .write_extent = {},'),
    'descriptor-proofs-shifted': ('const BufferWriteProof& proof{write_proofs[proof_index++]};', 'const BufferWriteProof& proof{write_proofs[proof_index ? 0 : proof_index++]};'),
    # JoinStorageInfo.
    'join-reader-erases-proof': ('            } else if (desc.is_written) {\n                it->write_extent = desc.write_extent;', '            } else {\n                it->write_extent = desc.write_extent;'),
    'join-written-source-not-taken': ('            } else if (desc.is_written) {\n                it->write_extent = desc.write_extent;', '            } else if (false) {\n                it->write_extent = desc.write_extent;'),
    'join-writers-not-merged': ('                MergeStorageWriteExtent(it->write_extent, desc.write_extent);', '                (void)0;'),
    'join-unknown-reason-lost': ('                if (it->write_extent.bounded && !both_proven) {', '                if (false) {'),
}


def run(header, rel, mutations, out, label, objects, argv, link_extra=()):
    selected = [name for name in argv if name in mutations]
    if argv and not selected:
        return 0
    return header_mutants.main(
        ROOT, header, rel, ROOT / 'src/tests/video_core/native_shader.cpp', SPEC, mutations, out, label, selected,
        warnings=['-w', '-DFMT_HEADER_ONLY'], extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
        link_args=[*link_extra, *objects, '-Wl,--unresolved-symbols=ignore-all'])


if __name__ == '__main__':
    argv = sys.argv[1:]
    unknown = set(argv) - set(HEADER_MUTATIONS) - set(PASS_MUTATIONS)
    if unknown:
        print(f'EXECUTOR ERROR: unknown mutation: {unknown}', file=sys.stderr)
        raise SystemExit(2)
    build = subprocess.run(['sh', str(HERE / 'ir_suite.sh')], env={**os.environ, 'NATIVE_IR_BUILD_ONLY': '1'})
    if build.returncode:
        print('EXECUTOR ERROR: the IR objects do not build; no mutation result is valid', file=sys.stderr)
        raise SystemExit(2)
    objects = sorted(str(p) for p in (IR / 'obj').glob('*.o'))
    if not objects:
        print('EXECUTOR ERROR: no IR objects after the build', file=sys.stderr)
        raise SystemExit(2)
    # The header is included by the pass too: a header mutant has to rebuild the pass against the mutated copy, or the
    # pass's own Merge would stay the real one. So both groups compile the pass from source (pass_unit.cpp includes it by
    # the path the mutant directory precedes) and drop its prebuilt object.
    without_pass = [o for o in objects if Path(o).name != PASS_OBJECT]
    if len(without_pass) != len(objects) - 1:
        print('EXECUTOR ERROR: the object of the pass is not where expected', file=sys.stderr)
        raise SystemExit(2)
    unit = [str(HERE / 'pass_unit.cpp')]
    code = run(ROOT / 'src' / HEADER_REL, HEADER_REL, HEADER_MUTATIONS, OUT / 'header', 'storage write extent header mutants',
               without_pass, argv, unit)
    if code:
        raise SystemExit(code)
    raise SystemExit(run(ROOT / 'src' / PASS_REL, PASS_REL, PASS_MUTATIONS, OUT / 'pass', 'store extent pass mutants',
                         without_pass, argv, unit))
