# SPDX-License-Identifier: GPL-3.0-or-later
"""IPA lowering, numeric IR location and real SPIR-V emission: normal assertions only."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
import header_mutants
IR = Path(os.environ.get('NATIVE_IR_OUT', '/tmp/native-ir'))
BACK = Path(os.environ.get('NATIVE_INTERPOLATION_OUT', '/tmp/native-interpolation'))
SIRIT = Path(os.environ['NATIVE_IPA_SIRIT'])
OUT = Path(os.environ.get('NATIVE_IPA_MUTANTS_OUT', '/tmp/native-ipa-mutants'))
GROUPS = [
 ('shader_recompiler/frontend/ampere/lower_to_maxwell.h', False, {
   'ipa-centroid-refused': ('insn.Bits(76, 2) > 1 || insn.Bits(79, 1)', 'insn.Bits(76, 2) > 0 || insn.Bits(79, 1)'),
   'ipa-location-dropped': ('(u64{insn.Bits(64, 8)} << 30) | (u64{insn.Bits(76, 2)} << 52) |', '(u64{insn.Bits(64, 8)} << 30) |'),
   'ipa-wrong-attribute': ('(u64{insn.Bits(64, 8)} << 30) | (u64{insn.Bits(76, 2)} << 52) |', '(u64{insn.Bits(64, 8) ^ 1U} << 30) | (u64{insn.Bits(76, 2)} << 52) |'),
   'ipa-offset-mode-accepted': ('insn.Bits(76, 2) > 1 || insn.Bits(79, 1)', 'insn.Bits(76, 2) > 2 || insn.Bits(79, 1)'),
 }),
 ('shader_recompiler/frontend/ir/ir_emitter.cpp', False, {
   'ipa-ir-location-dropped': ('Flags{sample}, attribute, vertex', 'Flags{AttributeSample::Default}, attribute, vertex'),
 }),
 ('shader_recompiler/frontend/maxwell/translate/impl/load_store_attribute.cpp', False, {
   'ipa-legacy-location-changed': ('env.HasNativeRegisterCopies() && ipa.sample_mode', 'ipa.sample_mode'),
   'ipa-perspective-w-at-center': ('const IR::F32 position_w{read_attribute(IR::Attribute::PositionW)};', 'const IR::F32 position_w{ir.GetAttribute(IR::Attribute::PositionW)};'),
 }),
 ('shader_recompiler/backend/spirv/emit_spirv_context_get_set.cpp', True, {
   'ipa-backend-centroid-load-dropped': ('return ctx.OpInterpolateAtCentroid(type, pointer);', 'return ctx.OpLoad(type, pointer);'),
   # O0.19.2: a centroid read of a builtin is a counted load, behind the stage refusal.
   'ipa-position-interpolated-again': ('ctx.Const(element)),\n            false, true);', 'ctx.Const(element)),\n            false, false);'),
   'ipa-pointcoord-interpolated-again': ('ctx.point_coord, ctx.u32_zero_value), false, true);', 'ctx.point_coord, ctx.u32_zero_value), false, false);'),
   'ipa-pointcoord-t-interpolated-again': ('ctx.point_coord, ctx.Const(1U)),\n                    false, true);', 'ctx.point_coord, ctx.Const(1U)),\n                    false, false);'),
   'ipa-position-x-counted-as-w': ('++(attr == IR::Attribute::PositionW ?', '++(attr == IR::Attribute::PositionW || attr == IR::Attribute::PositionX ?'),
   'ipa-builtin-load-uncounted': ('++(attr == IR::Attribute::PositionW ? ctx.centroid_position_w_loads\n                                                : ctx.centroid_builtin_loads);', ''),
   'ipa-capability-on-any-centroid': ('        if (builtin) {\n', '        ctx.AddCapability(spv::Capability::InterpolationFunction);\n        if (builtin) {\n'),
   'ipa-stage-check-after-builtin': ('if (ctx.stage != Stage::Fragment || type.value != ctx.F32[1].value)', 'if (!builtin && (ctx.stage != Stage::Fragment || type.value != ctx.F32[1].value))'),
 }),
 ('shader_recompiler/backend/spirv/spirv_emit_context.cpp', True, {
   'ipa-flat-input-interpolated': ('input_generics[index].flat = is_integer || info.interpolation[index] == Interpolation::Flat;', 'input_generics[index].flat = false;'),
 }),
 ('shader_recompiler/backend/glsl/emit_glsl_context_get_set.cpp', True, {
   'ipa-glsl-centroid-load-dropped': ('if (centroid && ctx.info.interpolation[index] != Interpolation::Flat)', 'if (false && ctx.info.interpolation[index] != Interpolation::Flat)'),
   'ipa-glsl-builtin-silently-centered': ('if (centroid) throw NotImplementedException("Centroid builtin input in GLSL");\n        ctx.AddF32("{}={}{}.{};", inst, input_decorator, ctx.position_name, swizzle);', 'ctx.AddF32("{}={}{}.{};", inst, input_decorator, ctx.position_name, swizzle);'),
 }),
]
if __name__ == '__main__':
    unknown = set(sys.argv[1:]) - {name for _, _, mutations in GROUPS for name in mutations}
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutations: {unknown}", file=sys.stderr)
        raise SystemExit(2)
    subprocess.run(['sh',str(ROOT/'tools/native-interpolation-harness/run.sh')], check=True,
                   env={**os.environ,'NATIVE_INTERPOLATION_BUILD_ONLY':'1'})
    sources = {p.name: p for p in (IR/'obj').glob('*.o')}
    base_links = [str(p) for p in sources.values()]
    ctx_index = 1 + len(list((SIRIT/'src/instructions').glob('*.cpp')))
    backend_sources = {
        'spirv_emit_context.cpp': BACK/'obj'/f'{ctx_index}.o',
        'emit_spirv_context_get_set.cpp': BACK/'obj'/f'{ctx_index+1}.o',
        'emit_glsl_context_get_set.cpp': BACK/'obj'/f'{ctx_index+3}.o',
    }
    for rel, backend, mutations in GROUPS:
        if sys.argv[1:] and not set(sys.argv[1:]).intersection(mutations): continue
        selected = [x for x in sys.argv[1:] if x in mutations]
        links = list(base_links)
        args = ['-O0','-g0']
        if rel.endswith('.cpp'):
            args += ['-include',rel]
            name = 'src_' + rel.replace('/','_') + '.o'
            if name in sources: links.remove(str(sources[name]))
        if backend:
            links += [str(p) for p in sorted((BACK/'obj').glob('*.o')) if p != backend_sources.get(Path(rel).name)]
        links += ['-Wl,--unresolved-symbols=ignore-all']
        test = ROOT/'src/tests/video_core'/('native_interpolation.cpp' if backend else 'native_shader.cpp')
        code=header_mutants.main(ROOT,ROOT/'src'/rel,rel,test,
            '[native-interpolation]' if backend else 'Native IPA*,Native constant interpolation*',
            mutations,OUT/Path(rel).stem,'IPA '+Path(rel).name,selected,
            warnings=['-w','-DFMT_HEADER_ONLY'],extra_includes=[IR/'fmtinc',IR/'spvinc',SIRIT/'include'],
            compile_args=args,link_args=links)
        if code: raise SystemExit(code)
