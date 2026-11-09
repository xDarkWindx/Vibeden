#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import os
import sys
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/common'))
import header_mutants
IR=Path(os.environ.get('NATIVE_IR_OUT','/tmp/native-ir'))
rel='shader_recompiler/frontend/ampere/lower_to_maxwell.h'
anchor='if (native_predicate == 7) {\n                // Adapted from Eglantine 78743f3:'
mutations={
 'hmma-compact-default-disabled':(anchor,anchor.replace('native_predicate == 7','false && native_predicate == 7')),
 'hmma-guarded-helper-enabled':(anchor,anchor.replace('native_predicate == 7','native_predicate == 7 || native_predicate == 0')),
}
if __name__=='__main__':
    raise SystemExit(header_mutants.main(ROOT,ROOT/'src'/rel,rel,ROOT/'src/tests/video_core/native_shader.cpp',
        'Native compact HMMA*',mutations,Path(os.environ.get('HMMA_LOWER_MUTANTS_OUT','/tmp/hmma-lower-mutants')),
        'HMMA lower',sys.argv[1:],warnings=['-w','-DFMT_HEADER_ONLY'],extra_includes=[IR/'fmtinc',IR/'spvinc'],
        compile_args=['-O0','-g0'],link_args=[*[str(p) for p in sorted((IR/'obj').glob('*.o'))],'-Wl,--unresolved-symbols=ignore-all']))
