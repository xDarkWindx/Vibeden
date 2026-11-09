# SPDX-License-Identifier: GPL-3.0-or-later
"""S12 per-family sensitivity on the shared assertion-only executor; production headers are never edited.

Usage: python3 s12_mutants.py [family-or-mutation-name...]  (run ir_suite.sh once first for the objects)
Each family names its Catch2 spec; a mutation counts only when it dies by an assertion (header_mutants classifier)."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/common'))
import header_mutants
IR = Path(os.environ.get('NATIVE_IR_OUT', '/tmp/native-ir'))
OUT = Path(os.environ.get('NATIVE_S12_MUTANTS_OUT', '/tmp/native-s12-mutants'))
L = 'lower_to_maxwell.h'
# family -> (catch2 spec, {file: {mutation: (old, new)}})
FAMILIES = {
 'ldc-segmented': ('Native indexed constant load*', {L: {
   'ldc-is-refused': ('(width != 0 && width != 4 && width != 5) || (mode != 0 && mode != 2) || insn.Bits(91, 1) ||', '(width != 0 && width != 4 && width != 5) || mode != 0 || insn.Bits(91, 1) ||'),
   'ldc-mode-dropped': ('(u64{insn.Bits(54, 5)} << 36) | (u64{mode} << 44) | (u64{width} << 48));', '(u64{insn.Bits(54, 5)} << 36) | (u64{width} << 48));'),
 }}),
 'csmtest': ('Native CSMTEST*', {L: {
   'csm-not-lowered': ('case 0x80d: { // CSMTEST (a test of shading-mode state): outputs are taken as false.', 'case 0x80e: { // CSMTEST (a test of shading-mode state): outputs are taken as false.'),
   'csm-guard-write-not-last': ('const std::array<u32, 2> ordered = (first == guard) ? std::array<u32, 2>{second, first}\n                                                                : std::array<u32, 2>{first, second};', 'const std::array<u32, 2> ordered = std::array<u32, 2>{first, second};'),
   'csm-second-output-dropped': ('for (size_t i = 0; i < ordered.size(); ++i) {', 'for (size_t i = 0; i < 1; ++i) {'),
 }}),
 'bindless-2d-depth': ('Native scalar bindless 2D*', {L: {
   'dc-refused': ('(insn.words[2] & ~(0x04000000U | 0x1000U | 0x4000U)) != 0x001e01ff', '(insn.words[2] & ~(0x04000000U | 0x1000U)) != 0x001e01ff'),
   'dc-flag-dropped': ('(u64{offset} << 36) | (u64{depth} << 50) | (u64{7} << 51)', '(u64{offset} << 36) | (u64{7} << 51)'),
 }}),
}
if __name__ == '__main__':
    names = set(sys.argv[1:])
    known = set(FAMILIES) | {m for _, groups in FAMILIES.values() for g in groups.values() for m in g}
    if names - known:
        print(f'EXECUTOR ERROR: unknown: {names - known}', file=sys.stderr); raise SystemExit(2)
    build = subprocess.run(['sh', str(ROOT / 'tools/native-shader-harness/ir_suite.sh')], env={**os.environ, 'NATIVE_IR_BUILD_ONLY': '1'})
    if build.returncode: raise SystemExit(2)
    for family, (spec, groups) in FAMILIES.items():
        for file, mutations in groups.items():
            sel = [x for x in sys.argv[1:] if x in mutations]
            if names and family not in names and not sel: continue
            rel = 'shader_recompiler/frontend/ampere/' + file
            code = header_mutants.main(ROOT, ROOT / 'src' / rel, rel, ROOT / 'src/tests/video_core/native_shader.cpp',
                spec, mutations, OUT / (family + '-' + Path(file).stem), 'S12 ' + family + ' ' + file, sel,
                warnings=['-w', '-DFMT_HEADER_ONLY'], extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
                link_args=[*[str(p) for p in sorted((IR / 'obj').glob('*.o'))], '-Wl,--unresolved-symbols=ignore-all'])
            if code: raise SystemExit(code)
