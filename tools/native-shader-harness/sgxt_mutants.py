# SPDX-License-Identifier: GPL-3.0-or-later
"""S10 SGXT sensitivity on the shared assertion-only executor; production headers are never edited."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/common'))
import header_mutants
IR = Path(os.environ.get('NATIVE_IR_OUT','/tmp/native-ir'))
OUT = Path(os.environ.get('NATIVE_SGXT_MUTANTS_OUT','/tmp/native-sgxt-mutants'))
GROUPS = {
 'lower_to_maxwell.h': {
   'sgxt-not-lowered': ('case 0x81a: { // SGXT[.U32]', 'case 0x81b: { // SGXT[.U32]'),
   'sgxt-signedness-dropped': ('(u64{insn.words[1] << 8} << 20) | (u64{insn.Bits(73, 1)} << 48)', '(u64{insn.words[1] << 8} << 20)'),
   'sgxt-width-off-by-one': ('u64{insn.words[1] << 8}', 'u64{(insn.words[1] ? insn.words[1] - 1 : 0) << 8}'),
   'sgxt-wrong-source': ('emit(base(0x3800000000000000ULL) | (u64{insn.Bits(24, 8)} << 8) |', 'emit(base(0x3800000000000000ULL) | (dest << 8) |'),
   'sgxt-width-guard-dropped': ('(insn.words[2] & ~0x200U) || insn.words[1] > 32 || dest >= 255', '(insn.words[2] & ~0x200U) || dest >= 255'),
   'sgxt-modifier-guard-dropped': ('(insn.words[2] & ~0x200U) || insn.words[1] > 32 || dest >= 255', 'insn.words[1] > 32 || dest >= 255'),
 },
 'register_pressure.h': {
   'sgxt-shadowing-dropped': ('    case 0x81a: operand(16); operand(24); break;', '    /* mutation: do not shadow SGXT */'),
 },
}
if __name__ == '__main__':
    unknown=set(sys.argv[1:])-{name for mutations in GROUPS.values() for name in mutations}
    if unknown:
        print(f'EXECUTOR ERROR: unknown mutations: {unknown}',file=sys.stderr);raise SystemExit(2)
    build=subprocess.run(['sh',str(ROOT/'tools/native-shader-harness/ir_suite.sh')],env={**os.environ,'NATIVE_IR_BUILD_ONLY':'1'})
    if build.returncode: raise SystemExit(2)
    for file,mutations in GROUPS.items():
        if sys.argv[1:] and not set(sys.argv[1:]).intersection(mutations): continue
        rel='shader_recompiler/frontend/ampere/'+file
        code=header_mutants.main(ROOT,ROOT/'src'/rel,rel,ROOT/'src/tests/video_core/native_shader.cpp',
            'Native SGXT*',mutations,OUT/Path(file).stem,'SGXT '+file,[x for x in sys.argv[1:] if x in mutations],
            warnings=['-w','-DFMT_HEADER_ONLY'],extra_includes=[IR/'fmtinc',IR/'spvinc'],compile_args=['-O0','-g0'],
            link_args=[*[str(p) for p in sorted((IR/'obj').glob('*.o'))],'-Wl,--unresolved-symbols=ignore-all'])
        if code: raise SystemExit(code)
