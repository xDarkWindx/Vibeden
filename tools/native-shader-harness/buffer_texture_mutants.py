# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the buffer-backed texture handle forms (docs/native-shader-gaps.md S13.1 and S13.2) on the shared
assertion-only executor: ir_opt/buffer_texture.h is mutated on a copy and the [buffer-texture-forms] cases of
native_shader.cpp run against it, one case at a time. TexturePass includes the header and has inline members of the
Tracker, so it is compiled from source against the mutated copy (texture_pass_unit.cpp) and its prebuilt object is left
out of the link.

Usage: python3 buffer_texture_mutants.py [mutation-name...]   (builds the IR objects through ir_suite.sh first)"""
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
OUT = Path(os.environ.get('NATIVE_BUFFER_TEXTURE_MUTANTS_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-buffer-texture-mutants'))
HEADER_REL = 'shader_recompiler/ir_opt/buffer_texture.h'
PASS_OBJECT = 'src_shader_recompiler_ir_opt_texture_pass.cpp.o'
SPEC = '[buffer-texture-forms]'

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # S13.43 item 3 (S13d): the records of a table that fit in its size.
    'count-one-too-many': ('    return {(u64{size} - record_end) / stride + 1, nullptr};', '    return {(u64{size} - record_end) / stride + 2, nullptr};'),
    'count-one-too-few': ('    return {(u64{size} - record_end) / stride + 1, nullptr};', '    return {(u64{size} - record_end) / stride, nullptr};'),
    'count-ignores-the-handle-field': ('    u64 record_end = u64{offset} + sizeof(u32);', '    u64 record_end = sizeof(u32);'),
    'count-ignores-the-exclusions': ('        record_end = (std::max)(record_end, u64{field.offset} + sizeof(u32));\n', ''),
    'count-takes-inactive-exclusions': ('        if (!field.mask) continue;\n        if (field.offset > stride || stride - field.offset < sizeof(u32))\n            return {0, "an exclusion field', '        if (field.offset > stride || stride - field.offset < sizeof(u32))\n            return {0, "an exclusion field'),
    'count-in-32-bits': ('    u64 record_end = u64{offset} + sizeof(u32);', '    u64 record_end = static_cast<u32>(offset + sizeof(u32));'),
    'count-no-fit-accepted': ('    if (u64{size} < record_end) return {0, "no whole record fits"};\n', '    if (u64{size} < record_end) return {1, nullptr};\n'),
    'count-multiple-of-the-stride-required': ('    if (u64{size} < record_end) return {0, "no whole record fits"};\n', '    if (u64{size} < record_end || size % stride) return {0, "no whole record fits"};\n'),
    'count-malformed-exclusion-accepted': ('            return {0, "an exclusion field is outside the record"};\n', '            continue;\n'),
    'count-size-word-not-checked': ('    if (!size) return {0, "the size word is zero"};\n', ''),
    'count-high-word-not-checked': ('    if (size_high) return {0, "the size does not fit in 32 bits"};\n', ''),
    # Form A: the field past the stride.
    'next-record-bias-dropped': ('bias = static_cast<u32>(records);', 'bias = 0;'),
    'next-record-offset-kept': ('        offset %= stride;\n', '        (void)stride;\n'),
    'next-record-misaligned-accepted': ('        if (offset & 3) return {};\n        const u64 records', '        const u64 records'),
    'next-record-unbounded': ('if (records > 0xffff) return {};', 'if (false) return {};'),
    'next-record-flag-dropped': ('        forms |= FormNextRecord;', '        (void)forms;'),
    'bias-not-materialized': ('address.index = ir.IAdd(address.base_index, ir.Imm32(address.index_bias));', 'address.index = address.base_index;'),
    'bias-emitted-per-use': ('found != final_cache.end()', 'false'),
    # S13-B1: the sum of the bias of a Phi handle goes after the leading Phi of the block, never among them.
    'bias-among-phi': ('IR::IREmitter ir{*block, IndexInsertPoint(*block, at)};', 'IR::IREmitter ir{*block, IR::Block::InstructionList::s_iterator_to(*at)};'),
    'index-insert-ignores-phi': ('if (IR::IsPhi(*at)) return', 'if (false) return'),
    'collect-bias-not-materialized': ('return Counted(Materialize(source_inst, *source));', 'return Counted(source);'),
    'record-identity-ignores-bias': ('field.index_bias == source.index_bias;', 'true;'),
    'array-identity-ignores-bias': ('a.stride == b.stride && a.index_bias == b.index_bias;', 'a.stride == b.stride;'),
    # Shift as a product.
    'shift-range-open': ('if (!k || *k < 2 || *k > 16) return {};', 'if (!k || *k < 2) return {};'),
    'shift-stride-is-the-count': ('return Product{inst->Arg(0), 1U << *k, true};', 'return Product{inst->Arg(0), *k, true};'),
    'shift-flag-dropped': ('product->shifted ? FormShiftProduct : 0U', '0U'),
    # Form B: the uniform wrapper.
    'vote-any-of-anything': ('condition->GetOpcode() == IR::Opcode::VoteAny && IsTrue(condition->Arg(0))', 'condition->GetOpcode() == IR::Opcode::VoteAny'),
    'vote-wrapper-flag-dropped': ('result = FindRaw(inst->Arg(1));\n                if (result) result->forms |= FormUniformWrapper;', 'result = FindRaw(inst->Arg(1));'),
    'shuffle-clamp-unchecked': ('Constant(shuffle.Arg(2)) != 31U ||', 'false ||'),
    'shuffle-segmentation-unchecked': ('Constant(shuffle.Arg(3)) != 0U', 'false'),
    'shuffle-ballot-unchecked': ('ballot->GetOpcode() == IR::Opcode::SubgroupBallot && IsTrue(ballot->Arg(0)) &&', 'ballot->GetOpcode() == IR::Opcode::SubgroupBallot &&'),
    'shuffle-negation-unchecked': ('negation->Arg(0).TryInstRecursive() == ballot)', 'true)'),
    'shuffle-uniformity-unproved': ('if (UniformLoad(inst->Arg(0))) {', 'if (true) {'),
    'uniform-expression-accepts-anything': ('    default:\n        return false;\n    }\n}\n\nclass Tracker {', '    default:\n        return true;\n    }\n}\n\nclass Tracker {'),
    'shuffle-wrapper-flag-dropped': ('result = FindRaw(inst->Arg(0));\n                if (result) result->forms |= FormUniformWrapper;', 'result = FindRaw(inst->Arg(0));'),
    'refusal-not-counted': ('++counts.refused_non_uniform;', '(void)0;'),
    # Form B2: the select between two addresses.
    'select-offsets-unchecked': ('if (arms[0]->offset != arms[1]->offset) return {};', '(void)0;'),
    'select-strides-unchecked': ('if (!arms[side] || (stride && stride != arms[side]->stride)) return {};', 'if (!arms[side]) return {};'),
    'select-constant-misaligned': ('if ((total & 3) || stride - field < 4) return {};', 'if (stride - field < 4) return {};'),
    'select-constant-unbounded': ('if (record > 0xffff) return {};', '(void)0;'),
    'select-arms-swapped': ('ir.Select(IR::U1{select->Arg(0)}, first, second)', 'ir.Select(IR::U1{select->Arg(0)}, second, first)'),
    'select-arm-bias-dropped': ('            if (!arm.index_bias) return arm.base_index;\n            const IR::U32 sum', '            return arm.base_index;\n            const IR::U32 sum'),
    'select-flag-dropped': ('arms[0]->forms | arms[1]->forms | FormAddressSelect;', 'arms[0]->forms | arms[1]->forms;'),
    # S13b: the declared table of sampling forms (docs/native-shader-gaps.md S13.11).
    'support-capability-ignored': ('if (needs_null && !null_descriptor) return SampleSupport::NeedsNullDescriptor;', '(void)null_descriptor;'),
    'support-array-dref-accepted': ('} else if (dref && is_depth && type == TextureType::Color2D) {', '} else if (dref && is_depth && (type == TextureType::Color2D || type == TextureType::ColorArray2D)) {'),
    'support-array-without-null': ('type == TextureType::ColorArray2D) {\n        needs_null = true;', 'type == TextureType::ColorArray2D) {\n        needs_null = false;'),
    'support-dref-depth-unchecked': ('} else if (dref && is_depth && type', '} else if (dref && type'),
    'support-sample-depth-accepted': ('if (sample && !is_depth && (type == TextureType::Color2D', 'if (sample && (type == TextureType::Color2D'),
    # S13c: the program of a record index built from the IR (docs/native-shader-gaps.md S13.28).
    'index-build-sub-as-add': ('case IR::Opcode::ISub32: return binary(Op::Sub);', 'case IR::Opcode::ISub32: return binary(Op::Add);'),
    'index-build-cbuf-extra-dropped': ('code.push_back(offset.U32() + extra);', 'code.push_back(offset.U32());'),
    # S13.33, S13c-B1: a read whose word the program cannot name as the shader reads it is not promoted.
    'index-build-unaligned-immediate-promoted': ('offset.U32() % width != 0 || !emit(Op::Cbuf)', '!emit(Op::Cbuf)'),
    'index-build-64-bit-read-aligned-to-4': ('return cbuf_word(source, sizeof(u64), *element * 4);', 'return cbuf_word(source, sizeof(u32), *element * 4);'),
    'index-build-64-bit-computed-offset-promoted': ('        if (width != sizeof(u32)) return false;\n', ''),
    'index-build-budget-ignored': ('if (++nodes > MAX_INDEX_PROGRAM_NODES) return false;', '++nodes;'),
    'index-build-accepts-anything': ('    default:\n        return false;\n    }\n}\n\nclass Tracker {', '    default:\n        return immediate(0);\n    }\n}\n\nclass Tracker {'),
    'index-build-computed-bank-accepted': ('        const auto index = Constant(source->Arg(0));', '        const std::optional<u32> index = Constant(source->Arg(0)).value_or(0U);'),
    'index-build-select-arms-swapped': ('case IR::Opcode::SelectU1: return build(0) && build(1) && build(2) && emit(Op::Select);', 'case IR::Opcode::SelectU1: return build(0) && build(2) && build(1) && emit(Op::Select);'),
    'index-build-bitfield-order': ('case IR::Opcode::BitFieldUExtract: return build(0) && build(1) && build(2) && emit(Op::BitFieldU);', 'case IR::Opcode::BitFieldUExtract: return build(0) && build(2) && build(1) && emit(Op::BitFieldU);'),
    # Forms of merged choices and the counts.
    'select-merge-forms-dropped': ('                    result->forms |= b->forms;', '                    (void)b;'),
    'phi-merge-forms-dropped': ('                if (result) for (const auto& input : inputs) result->forms |= input.forms;', '                (void)0;'),
    'count-next-record-dropped': ('            counts.next_record += (address->forms & FormNextRecord) != 0;', '            (void)0;'),
    'count-uniform-wrapper-dropped': ('            counts.uniform_wrapper += (address->forms & FormUniformWrapper) != 0;', '            (void)0;'),
    'count-shift-product-dropped': ('            counts.shift_product += (address->forms & FormShiftProduct) != 0;', '            (void)0;'),
    'count-address-select-dropped': ('            counts.address_select += (address->forms & FormAddressSelect) != 0;', '            (void)0;'),
    # Smell-D20: a search stopped at a ceiling is counted.
    'exclusion-candidate-ceiling-silent': ('        counts.exclusion_candidates_capped += hit.candidates ? 1 : 0;', ''),
    'exclusion-full-list-silent': ('            ++counts.exclusion_list_full;', ''),
}

if __name__ == '__main__':
    build = subprocess.run(['sh', str(HERE / 'ir_suite.sh')], env={**os.environ, 'NATIVE_IR_BUILD_ONLY': '1'})
    if build.returncode:
        print('EXECUTOR ERROR: the IR objects do not build; no mutation result is valid', file=sys.stderr)
        raise SystemExit(2)
    objects = sorted(str(p) for p in (IR / 'obj').glob('*.o'))
    without_pass = [o for o in objects if Path(o).name != PASS_OBJECT]
    if not objects or len(without_pass) != len(objects) - 1:
        print('EXECUTOR ERROR: the IR objects or the object of TexturePass are not where expected', file=sys.stderr)
        raise SystemExit(2)
    argv = sys.argv[1:]
    unknown = set(argv) - set(MUTATIONS)
    if unknown:
        print('unknown mutation: ' + ', '.join(sorted(unknown)), file=sys.stderr)
        raise SystemExit(2)
    raise SystemExit(header_mutants.main(
        ROOT, ROOT / 'src' / HEADER_REL, HEADER_REL, ROOT / 'src/tests/video_core/native_shader.cpp', SPEC, MUTATIONS, OUT,
        'buffer texture forms mutants', argv, warnings=['-w', '-DFMT_HEADER_ONLY'],
        extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
        link_args=[str(HERE / 'texture_pass_unit.cpp'), *without_pass, '-Wl,--unresolved-symbols=ignore-all']))
