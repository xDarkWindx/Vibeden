#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutate the actual emitted helper; classify only normal Catch2 assertion failures."""
from pathlib import Path
import os
import subprocess
import sys
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/common'))
from catch2_executor import run_controls
from header_mutants import exercise
IR=Path(os.environ.get('NATIVE_IR_OUT','/tmp/native-ir'))
BACKEND=Path(os.environ.get('NATIVE_HMMA_OUT','/tmp/native-hmma'))
OUT=Path(os.environ.get('HMMA_MUTANTS_OUT','/tmp/native-hmma-mutants'))
SIRIT=Path(os.environ['NATIVE_HMMA_SIRIT'])
SOURCE=ROOT/'src/shader_recompiler/backend/spirv/emit_spirv_tensor.cpp'
MUTATIONS={
 'hmma-a-b-fragments-swapped': ('''        for (u32 i = 0; i < 4; ++i)
            inputs[i] = ctx.OpCompositeExtract(u32ty, matrix_a, i);
        for (u32 i = 0; i < 2; ++i) {
            inputs[4 + i] = ctx.OpCompositeExtract(u32ty, matrix_b, i);''', '''        for (u32 i = 0; i < 4; ++i)
            inputs[i] = i < 2 ? ctx.OpCompositeExtract(u32ty, matrix_b, i) : ctx.OpCompositeExtract(u32ty, matrix_a, i);
        for (u32 i = 0; i < 2; ++i) {
            inputs[4 + i] = ctx.OpCompositeExtract(u32ty, matrix_a, i);'''),
 'hmma-intermediate-rounding-dropped': ('const Id round_now = ctx.OpIEqual(ctx.U1, component, imm(3));','const Id round_now = ctx.OpIEqual(ctx.U1, pair, imm(7));'),
 'hmma-summation-order-reversed': ('for (u32 half = 0; half < 2; ++half)', 'for (s32 half = 1; half >= 0; --half)'),
 'hmma-row-lane-bit-dropped': ('const Id row_base = and_(lane, 28);','const Id row_base = and_(lane, 24);'),
 'hmma-subgroup-refusal-dropped': ('''if (ctx.profile.supported_spirv < 0x00010300 || !ctx.profile.GuaranteesGuestWarpSize(program.stage) ||
            ctx.profile.has_broken_spirv_subgroup_shuffle)''','if (false)'),
 # Profile::GuaranteesGuestWarpSize is an inline header function; these replace the call with mutated copies of its
 # logic so only the tensor object is rebuilt. Dropping the stage's subgroup support is not listed: the emitter then
 # reads an undefined lane id and aborts (SIGABRT), which the executor does not count as a kill.
 'hmma-required-size-ignored': ('!ctx.profile.GuaranteesGuestWarpSize(program.stage)',
  '(!ctx.profile.SupportsSubgroupStage(program.stage) || ctx.profile.max_subgroup_size != 32 || ctx.profile.warp_size_potentially_larger_than_guest)'),
 'hmma-required-size-any-stage': ('!ctx.profile.GuaranteesGuestWarpSize(program.stage)',
  '!(ctx.profile.SupportsSubgroupStage(program.stage) && ((ctx.profile.max_subgroup_size == 32 && !ctx.profile.warp_size_potentially_larger_than_guest) || ctx.profile.required_guest_warp_size_stages != 0))'),
 'hmma-exact-32-path-dropped': ('!ctx.profile.GuaranteesGuestWarpSize(program.stage)',
  '!(ctx.profile.SupportsSubgroupStage(program.stage) && (ctx.profile.required_guest_warp_size_stages & (1u << static_cast<u32>(program.stage))) != 0)'),
}
if __name__=='__main__':
    if set(sys.argv[1:])-set(MUTATIONS): raise SystemExit('Unknown mutant')
    OUT.mkdir(parents=True,exist_ok=True)
    protocol=run_controls(OUT/'executor-controls',dict(os.environ))
    flags=['-std=c++20','-O0','-g0','-w','-DFMT_HEADER_ONLY','-I',str(IR/'fmtinc'),'-I',str(IR/'spvinc'),'-I',str(SIRIT/'include'),'-I',str(ROOT/'src')]
    obj=OUT/'cases.o'
    subprocess.run([os.environ.get('CXX','g++'),*flags,'-c',str(ROOT/'src/tests/video_core/native_hmma.cpp'),'-o',str(obj)],check=True)
    targets=[]
    for line in (BACKEND/'objects.mk').read_text().splitlines():
        if line.endswith(': '+str(SOURCE)): targets.append(Path(line.split(': ',1)[0]))
    if len(targets)!=1: raise RuntimeError('Tensor object not found unambiguously')
    objects=[str(p) for p in sorted((BACKEND/'obj').glob('*.o')) if p!=targets[0]]
    selected={n:m for n,m in MUTATIONS.items() if not sys.argv[1:] or n in sys.argv[1:]}
    for name,mutation in [('control',None),*selected.items()]:
        out=OUT/name;out.mkdir(parents=True,exist_ok=True)
        source=SOURCE.read_text()
        if mutation:
            old,new=mutation
            if source.count(old)!=1: raise RuntimeError('Mutation anchor count for '+name)
            source=source.replace(old,new)
        cpp=out/'tensor.cpp';cpp.write_text(source)
        candidate=out/'tensor.o';binary=out/'bin';binary.unlink(missing_ok=True)
        with (out/'build.log').open('w') as log:
            subprocess.run([os.environ.get('CXX','g++'),*flags,'-c',str(cpp),'-o',str(candidate)],check=True,stdout=log,stderr=subprocess.STDOUT)
            subprocess.run([os.environ.get('CXX','g++'),str(obj),str(candidate),*objects,*[str(p) for p in sorted((IR/'obj').glob('*.o'))],'-lCatch2Main','-lCatch2','-Wl,--unresolved-symbols=ignore-all','-o',str(binary)],check=True,stdout=log,stderr=subprocess.STDOUT)
        total,killed=exercise(binary,out,protocol,'[native-hmma]')
        print(f'{name}: {len(killed)}/{total} killed: {killed}',flush=True)
        if (name=='control' and killed) or (name!='control' and not killed): raise RuntimeError('Failed control or survived mutation')
