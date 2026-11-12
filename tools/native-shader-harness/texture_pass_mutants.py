# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of what TexturePass decides for a buffer-backed texture handle (docs/native-shader-gaps.md S13.28): one
record read for each draw when the index is uniform, the cap and the message of a table, the identity of the descriptor and
the renumbering of the index programs when two vertex programs are joined. texture_pass.cpp is mutated on a copy (the
directory of a mutant comes before src/ on the include path, as for buffer_texture_mutants.py) and the
[buffer-texture-index] cases of native_shader.cpp run against it, one case at a time.

Usage: python3 texture_pass_mutants.py [mutation-name...]   (builds the IR objects through ir_suite.sh first)"""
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
OUT = Path(os.environ.get('NATIVE_TEXTURE_PASS_MUTANTS_OUT', Path(os.environ.get('TMPDIR', '/tmp')) / 'native-texture-pass-mutants'))
FILE_REL = 'shader_recompiler/ir_opt/texture_pass.cpp'
PASS_OBJECT = 'src_shader_recompiler_ir_opt_texture_pass.cpp.o'
SPEC = '[buffer-texture-index]'

# Each pattern must occur exactly once in the file.
MUTATIONS = {
    'one-record-never': ('            if (BufferTexture::UniformExpression(source->index, uniform_budget) &&', '            if (false && BufferTexture::UniformExpression(source->index, uniform_budget) &&'),
    'one-record-count-two': ('                addr.count = 1;\n                // The size of the table', '                addr.count = 2;\n                // The size of the table'),
    'one-record-size-in-identity': ('addr.buffer_source = {source->offset, source->stride, 0, true, query};', 'addr.buffer_source = {source->offset, source->stride, 1, true, query};'),
    'one-record-program-not-shared': ('                auto it = std::ranges::find(programs, index_code);\n                if (it == programs.end()) it = programs.insert(programs.end(), std::move(index_code));',
                                      '                auto it = programs.insert(programs.end(), std::move(index_code));'),
    'one-record-program-never-added': ('if (it == programs.end()) it = programs.insert(programs.end(), std::move(index_code));', 'if (it == programs.end()) it = programs.begin();'),
    'identity-ignores-the-program': ('desc.index_program == existing.index_program && source == existing_source;', 'source == existing_source;'),
    'descriptor-drops-the-program': ('.index_program = cbuf.index_program,', '.index_program = ~0U,'),
    'cap-ignored': ('            above(host_info.max_buffer_texture_elements, "above the cap of table elements");\n', ''),
    'cap-one-too-many': ('above(host_info.max_buffer_texture_elements, ', 'above(host_info.max_buffer_texture_elements + 1, '),
    'cap-one-too-few': ('above(host_info.max_buffer_texture_elements, ', 'above(host_info.max_buffer_texture_elements - 1, '),
    'limit-one-too-few': ('if (refusal || elements <= bound) return;', 'if (refusal || elements < bound) return;'),
    'per-stage-limit-ignored': ('            above(host_info.max_per_stage_descriptor_sampled_images, "above the per-stage sampled image limit");\n', ''),
    'refusal-without-the-limit': ('limit ? fmt::format(", limit {}", limit) : std::string{});', 'std::string{});'),
    'refusal-without-the-condition': ('size, source->stride, source->offset, elements, refusal,', 'size, source->stride, source->offset, elements, "",'),
    # S13.43 (S13d): the index of a buffer-backed table is clamped to its last element, and its count takes the exclusions.
    'table-index-unclamped': ('IR::Value{ir.UMin(cbuf.dynamic_offset, ir.Imm32(count - 1))} :', 'IR::Value{cbuf.dynamic_offset} :'),
    'table-index-clamped-to-count': ('IR::Value{ir.UMin(cbuf.dynamic_offset, ir.Imm32(count - 1))} :', 'IR::Value{ir.UMin(cbuf.dynamic_offset, ir.Imm32(count))} :'),
    'table-count-ignores-the-exclusions': ('source->stride, exclusions);', 'source->stride, std::array<BufferTextureExclusion, 4>{});'),
    'table-exclusions-dropped': ('            addr.buffer_source.exclusions = exclusions;\n', ''),
    'join-not-renumbered': ('joined.index_program = static_cast<u32>(it - base.index_programs.begin());', 'joined.index_program = desc.index_program;'),
    'join-program-never-added': ('if (it == base.index_programs.end()) it = base.index_programs.insert(base.index_programs.end(), code);', 'if (it == base.index_programs.end()) it = base.index_programs.begin();'),
    # S13.33, S13c-B3: a one-record descriptor of the second vertex program that changes its number is refused.
    'join-moved-one-record-accepted': ('if (desc.index_program != ~0U && joined_index != source_index) {', 'if (false) {'),
    'join-moved-found-descriptor-accepted': ('if (desc.index_program != ~0U && joined_index != source_index) {', 'if (desc.index_program != ~0U && joined_index != source_index && joined_index + 1 == base.texture_descriptors.size()) {'),
    'join-kept-one-record-refused': ('if (desc.index_program != ~0U && joined_index != source_index) {', 'if (desc.index_program != ~0U) {'),
    # S13.35: the mirror, a table of the source that leaves its number to a one-record descriptor.
    'join-mirror-accepted': ('        if (onto_one_record) {', '        if (false) {'),
    'join-any-moved-table-refused': ('                                     base.texture_descriptors[source_index].index_program != ~0U;', '                                     true;'),
    'join-mirror-for-any-texture': ('joined_index != source_index && desc.buffer_source.enabled &&', 'joined_index != source_index &&'),
    'join-mirror-for-a-kept-number': ('const bool onto_one_record = joined_index != source_index && desc.buffer_source.enabled &&', 'const bool onto_one_record = desc.buffer_source.enabled &&'),
    'join-unknown-program-guessed': ('const auto& code = source.index_programs.at(desc.index_program);', 'const auto& code = [&]() -> const std::vector<u32>& { static const std::vector<u32> none; return desc.index_program < source.index_programs.size() ? source.index_programs[desc.index_program] : none; }();'),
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
        ROOT, ROOT / 'src' / FILE_REL, FILE_REL, ROOT / 'src/tests/video_core/native_shader.cpp', SPEC, MUTATIONS, OUT,
        'texture pass mutants', argv, warnings=['-w', '-DFMT_HEADER_ONLY'],
        extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
        link_args=[str(HERE / 'texture_pass_unit.cpp'), *without_pass, '-Wl,--unresolved-symbols=ignore-all']))
