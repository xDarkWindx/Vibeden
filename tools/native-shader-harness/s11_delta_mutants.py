#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Real translation-unit mutants, assertion-only classification by the common Catch2 executor."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/common'))
from catch2_executor import run_controls
from header_mutants import exercise
IR=Path(os.environ.get('NATIVE_IR_OUT','/tmp/native-ir'))
OUT=Path(os.environ.get('S11_DELTA_MUTANTS_OUT','/tmp/s11-delta-mutants'))
GROUPS={
 'b1': ('ir_opt/rescaling_pass.cpp','Resolution scaling preserves repeated*',{
  'repeated-default-refused': ('bitcast_inst->Flags<u32>() != 0xDEADBEEF &&\n                    bitcast_inst->Flags<IR::AttributeSample>()', 'bitcast_inst->Flags<IR::AttributeSample>()'),
 }),
}
def main():
    selected=sys.argv[1:] or list(GROUPS)
    if set(selected)-set(GROUPS): raise SystemExit('Unknown group')
    subprocess.run(['sh',str(ROOT/'tools/native-shader-harness/ir_suite.sh'),'Resolution scaling*'],check=True)
    protocol=run_controls(OUT/'executor-controls',dict(os.environ))
    flags=['-std=c++20','-O0','-g0','-w','-DFMT_HEADER_ONLY','-I',str(IR/'fmtinc'),'-I',str(IR/'spvinc'),'-I',str(ROOT/'src')]
    for group in selected:
        rel,spec,mutations=GROUPS[group]
        source=ROOT/'src/shader_recompiler'/rel
        objects=[str(p) for p in sorted((IR/'obj').glob('*.o')) if p.name!=('src_shader_recompiler_'+rel.replace('/','_')+'.o')]
        for name,mutation in [('control',None),*mutations.items()]:
            out=OUT/group/name;out.mkdir(parents=True,exist_ok=True)
            text=source.read_text()
            if mutation:
                old,new=mutation
                if text.count(old)!=1: raise RuntimeError(f'{name}: anchor count {text.count(old)}')
                text=text.replace(old,new)
            cpp=out/'source.cpp';cpp.write_text(text)
            obj=out/'source.o';binary=out/'bin';binary.unlink(missing_ok=True)
            with (out/'build.log').open('w') as log:
                subprocess.run([os.environ.get('CXX','g++'),*flags,'-c',str(cpp),'-o',str(obj)],check=True,stdout=log,stderr=subprocess.STDOUT)
                subprocess.run([os.environ.get('CXX','g++'),str(IR/'native_shader.o'),str(obj),*objects,'-lCatch2Main','-lCatch2','-pthread','-Wl,--unresolved-symbols=ignore-all','-o',str(binary)],check=True,stdout=log,stderr=subprocess.STDOUT)
            total,killed=exercise(binary,out,protocol,spec)
            print(f'{group}/{name}: {len(killed)}/{total} killed: {killed}',flush=True)
            if (name=='control' and killed) or (name!='control' and not killed): raise RuntimeError('control failure or survivor')
if __name__=='__main__': main()
