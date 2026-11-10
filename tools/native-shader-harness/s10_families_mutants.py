# SPDX-License-Identifier: GPL-3.0-or-later
"""S10.2 per-family sensitivity on the shared assertion-only executor; production headers are never edited.

Usage: python3 s10_families_mutants.py [family-or-mutation-name...]  (run ir_suite.sh once first for the objects)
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
OUT = Path(os.environ.get('NATIVE_S10_MUTANTS_OUT', '/tmp/native-s10-mutants'))
L = 'lower_to_maxwell.h'
# family -> (catch2 spec, {file: {mutation: (old, new)}})
FAMILIES = {
 'uniform-handle-array': ('Native uniform-handle*', {L: {
   'uh-array-refused': ('const bool cube = dimension == 3, array = dimension == 5;', 'const bool cube = dimension == 3, array = false;'),
   'uh-array-type-2d': ('const u32 texture_type = cube ? 6U : array ? 3U : 2U;', 'const u32 texture_type = cube ? 6U : array ? 2U : 2U;'),
   'uh-array-layer-last': ('copy(250, a); copy(251, cube || array ? a + 1 : b);\n            if (cube || array) copy(252, b);',
                           'copy(251, a); copy(250, cube || array ? a + 1 : b);\n            if (cube || array) copy(252, b);'),
   'uh-array-guard-dropped': ('((cube || array) && ((cube && (a & 1)) || a + 1 >= reserved_register))', '((cube || array) && ((cube && (a & 1))))'),
 }}),
 'frnd-cbuf': ('Native FRND*', {L: {
   'frnd-cbuf-not-lowered': ('case 0x307: case 0xb07: {', 'case 0x307: case 0xbff: {'),
   'frnd-cbuf-register-source': ('(opcode == 0xb07 ? cbuf() : u64{insn.Bits(32, 8)} << 20)', '(u64{insn.Bits(32, 8)} << 20)'),
   'frnd-cbuf-mode-dropped': ('(u64{8 + insn.Bits(78, 2)} << 39) |', '(u64{8 + insn.Bits(78, 1)} << 39) |'),
   'frnd-cbuf-neg-abs-swapped': ('(u64{insn.Bits(63, 1)} << 45) |\n                 (u64{insn.Bits(62, 1)} << 49));\n            break;\n        }\n        case 0x321:', '(u64{insn.Bits(62, 1)} << 45) |\n                 (u64{insn.Bits(63, 1)} << 49));\n            break;\n        }\n        case 0x321:'),
   'frnd-cbuf-address-guard-dropped': ('if (opcode == 0xb07 && !valid_cbuf()) return fail(index, "native constant buffer address");', ''),
   'frnd-format-guard-dropped': ('insn.Bits(86, 6)) return fail(index, "native floating round format");\n            if (opcode == 0xb07', 'false) return fail(index, "native floating round format");\n            if (opcode == 0xb07'),
 }}),
 'uniform-shift': ('Native uniform register shifts*,Native uniform immediate right*,Native uniform low-word*', {L: {
   'ush-right-ignored': ('emit((right ? 0x5c28000000070000ULL : 0x5c48000000070000ULL)', 'emit((false ? 0x5c28000000070000ULL : 0x5c48000000070000ULL)'),
   'ush-wrap-forced': ('(u64{source} << 20) | (u64{wrap} << 39));', '(u64{source} << 20) | (u64{1} << 39));'),
   'ush-wrap-dropped': ('(u64{source} << 20) | (u64{wrap} << 39));', '(u64{source} << 20));'),
   'ush-right-wrap-accepted': ('|| (right && wrap)) {', ') {'),
   'ush-high-result-swapped': ('if (high_result && low == 63) carrier = uniform_register(high);\n            else if (!high_result && high == 63) carrier = uniform_register(low);',
                               'if (high_result && low == 63) carrier = uniform_register(low);\n            else if (!high_result && high == 63) carrier = uniform_register(high);'),
   'ush-imm-right-low-dropped': ('if (insn.words[2] == 0x0800163f && low < 63 && dst < 63 && insn.words[1] <= 32) {', 'if (false) {'),
   'ush-imm-right-low-signed': ('(u64{uniform_register(low)} << 8) | (u64{insn.words[1]} << 20));', '(u64{uniform_register(low)} << 8) | (u64{insn.words[1]} << 20) | (u64{1} << 48));'),
   'ush-imm-right-amount-unbounded': ('if (insn.words[2] == 0x0800163f && low < 63 && dst < 63 && insn.words[1] <= 32) {', 'if (insn.words[2] == 0x0800163f && low < 63 && dst < 63) {'),
 }}),
 'global-reduction-offset': ('Native global reduction*,Native global F32*,Native uniform global reduction*', {L: {
   'red-offset-dropped': ('(u64{static_cast<u32>(red_offset) & 0xfffffU} << 28)', '(u64{0} << 28)'),
   'red-offset-unsigned': ('(u64{static_cast<u32>(red_offset) & 0xfffffU} << 28)', '(u64{insn.Bits(40, 24) & 0x7ffffU} << 28)'),
   'red-offset-range-dropped': ('if (red_offset < -0x80000 || red_offset > 0x7ffff)\n                return fail(index, "native global reduction mode");', ''),
   'red-offset-range-off-by-one': ('red_offset > 0x7ffff)', 'red_offset > 0x80000)'),
 }}),
 'texel-fetch-offsets': ('Native texel fetch with*', {L: {
   'tld-offset-flag-ignored': ('const bool offsets = insn.Bits(76, 1) != 0;\n            if (split) {', 'const bool offsets = false;\n            if (split) {'),
   'tld-offset-encoding-lost': ('(u64{offsets ? 4U : array ? 8U : volume ? 7U : dimension == 0 ? 0U : 2U} << 53)', '(u64{array ? 8U : volume ? 7U : dimension == 0 ? 0U : 2U} << 53)'),
   'tld-offset-3d-accepted': ('(offsets && (dimension != 1 || (source_a & 1) || source_a >= 254 || source_b == 255)) ||', '(offsets && ((source_a & 1) || source_a >= 254 || source_b == 255)) ||'),
   'tld-offset-odd-pair-accepted': ('(offsets && (dimension != 1 || (source_a & 1) || source_a >= 254 || source_b == 255)) ||', '(offsets && (dimension != 1 || source_a >= 254 || source_b == 255)) ||'),
   'tld-offset-rz-accepted': ('(offsets && (dimension != 1 || (source_a & 1) || source_a >= 254 || source_b == 255)) ||', '(offsets && (dimension != 1 || (source_a & 1) || source_a >= 254)) ||'),
 }}),
 'gather-general': ('Native gather*,Native texture gathers*', {L: {
   'gather-depth-flag-dropped': ('(u64{offset} << 36) | (u64{insn.Bits(90, 1)} << 49) | (u64{depth} << 50) | (u64{7} << 51) |\n                     (u64{offset_mode} << 54)', '(u64{offset} << 36) | (u64{insn.Bits(90, 1)} << 49) | (u64{7} << 51) |\n                     (u64{offset_mode} << 54)'),
   'gather-offset-mode-dropped': ('(u64{offset_mode} << 54) | (u64{insn.Bits(87, 2)} << 56));\n                if (half_results)', '(u64{insn.Bits(87, 2)} << 56));\n                if (half_results)'),
   'gather-meta-source-lost': ('for (u32 i = 0; i < meta; ++i) copy(246 + i, element(source_b, i));', 'for (u32 i = 1; i < meta; ++i) copy(246 + i, element(source_b, i));'),
   'gather-coordinate-split-swapped': ('copy(250 + i, i < in_a ? element(source_a, i) : element(source_b, i - in_a));', 'copy(250 + i, i < in_a ? element(source_b, i) : element(source_a, i - in_a));'),
   'gather-half-order-swapped': ('pack(static_cast<u32>(dest), 250, count > 1 ? 251U : 255U);', 'pack(static_cast<u32>(dest), count > 1 ? 251U : 255U, 250);'),
   'gather-half-second-pair-lost': ('if (count > 2) pack(second, 252, count > 3 ? 253U : 255U);', ''),
   'gather-half-array-accepted': ('(half_results && array_gather) ||', ''),
   'gather-offset-mode-3-accepted': ('(insn.Bits(61, 3) != 1 && !array_gather) || offset_mode == 3 ||', '(insn.Bits(61, 3) != 1 && !array_gather) ||'),
   'gather-offset-source-rz-accepted': ('(offset_mode && source_b == 255) ||\n                    (source_a != 255 && source_a + in_a', '(source_a != 255 && source_a + in_a'),
   'gather-half-single-dest-accepted': ('(half_results && (dest == 255 || (second == 255 && count > 2))))', '(half_results && (dest == 255)))'),
 }}),
 'warp-signed-extrema': ('Native warp s*,Native warp sum*', {L: {
   'redux-signed-ignored': ('const bool signed_order = insn.Bits(73, 1) != 0;\n            if (dest >= 63 || insn.words[1] ||', 'const bool signed_order = false;\n            if (dest >= 63 || insn.words[1] ||'),
   'redux-flip-in-dropped': ('if (signed_order) flip(251);', ''),
   'redux-flip-out-dropped': ('if (signed_order) flip(target);\n            break;', 'break;'),
   'redux-flip-wrong-bit': ('(u64{0x80000000U} << 20) | (u64{2} << 53));\n            };', '(u64{0x40000000U} << 20) | (u64{2} << 53));\n            };'),
   'redux-signed-sum-accepted': ('(signed_order && !minimum && !maximum) || native_predicate != 7)', 'native_predicate != 7)'),
   'redux-max-as-min': ('(u64{7} << 39) | (u64{maximum} << 42));', '(u64{7} << 39));'),
 }}),
 'half-predicate-compare': ('Native packed half predicate*,Half predicate H_AND*', {L: {
   'hsetp-compare-fixed-geu': ('(u64{a.reg} << 8) | (u64{b.reg} << 20) |\n                 (u64{insn.Bits(76, 4)} << 35)','(u64{a.reg} << 8) | (u64{b.reg} << 20) |\n                 (u64{14} << 35)'),
   'hsetp-compare-field-refused': ('if (insn.Bits(16, 8) || (insn.words[2] & ~0x07fefce0U) ||', 'if (insn.Bits(76, 4) != 14 || insn.Bits(16, 8) || (insn.words[2] & ~0x07fefce0U) ||'),
   'hsetp-compare-ordering-flipped': ('(u64{a.reg} << 8) | (u64{b.reg} << 20) |\n                 (u64{insn.Bits(76, 4)} << 35)','(u64{a.reg} << 8) | (u64{b.reg} << 20) |\n                 (u64{insn.Bits(76, 4) ^ 8U} << 35)'),
 }}),
 'global-store-zero': ('Native wide global stores*', {L: {
   'stg-rz-word-reads-other-register': ('(data == 255 ? 255U : data + word) |', '(data == 255 ? 254U - word : data + word) |'),
   'stg-rz-wide-refused': ('if (!sized_store && !narrow && (width > 6 || (data != 255 &&\n                ((data & ((1U << (width - 4)) - 1)) || data + (1U << (width - 4)) > reserved_register))))',
                           'if (!sized_store && !narrow && (width > 6 || (data == 255 ? width != 4 :\n                ((data & ((1U << (width - 4)) - 1)) || data + (1U << (width - 4)) > reserved_register))))'),
   'stg-misaligned-data-accepted': ('((data & ((1U << (width - 4)) - 1)) || data + (1U << (width - 4)) > reserved_register))))\n                return fail(index, "native global store width/register range");\n            if (sized_store',
                                    '(data + (1U << (width - 4)) > reserved_register))))\n                return fail(index, "native global store width/register range");\n            if (sized_store'),
 }}),
 'register-shadowing': ('Native register shadowing covers*', {'register_pressure.h': {
   'shadow-fsel-imm-dropped': ('    case 0x807: case 0x808: case 0x827: operand(16); operand(24); break;', '    case 0x807: case 0x827: operand(16); operand(24); break;'),
   'shadow-sel-imm-dropped': ('    case 0x807: case 0x808: case 0x827: operand(16); operand(24); break;', '    case 0x808: case 0x827: operand(16); operand(24); break;'),
   'shadow-high-multiply-dropped': ('    case 0x807: case 0x808: case 0x827: operand(16); operand(24); break;', '    case 0x807: case 0x808: operand(16); operand(24); break;'),
   'shadow-ldg-dropped': ('    case 0x381: {', '    case 0x3810: {'),
   'shadow-iabs-dropped': ('    case 0x213: operand(16); operand(32); break;', '    case 0x2130: operand(16); operand(32); break;'),
   'shadow-s2r-dropped': ('    case 0x919: operand(16); break;', '    case 0x9190: operand(16); break;'),
   'shadow-imad-dropped': ('    case 0x224: // IMAD, all-register form', '    case 0x2240: // IMAD, all-register form'),
   # No data-count mutant: the lowering already requires a 64/128-bit destination to be 2/4-aligned, so the whole operand
   # always sits in one quartet and the count cannot change the rewrite (an equivalent mutant, checked, not skipped).
 }}),
 'half-predicate-combine': ('Native packed half predicates combine*,Native packed half predicates still*,Half predicate H_AND*', {L: {
   'hsetp-input-predicate-fixed': ('(u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42) |\n                 (u64{insn.Bits(69, 2)} << 45)', '(u64{7} << 39) |\n                 (u64{insn.Bits(69, 2)} << 45)'),
   'hsetp-combine-dropped': ('(u64{insn.Bits(69, 2)} << 45) | (u64{a.swizzle} << 47)', '(u64{a.swizzle} << 47)'),
 }}),
 'uniform-reduction-operation': ('Native uniform global reduction*,Native uniform signed*', {L: {
   'red-uniform-add-only': ('if ((red_flags & ~(0xffU | 0x03800000U)) == 0x0c10e100 && address == 255 &&', 'if ((red_flags & ~0xffU) == 0x0c10e100 && address == 255 &&'),
 }}),
 'lop3-predicate-output': ('Native LOP3 with*', {L: {
   'lop3-predicate-discarded': ('(u64{insn.Bits(64, 8)} << 39) | (u64{pred_target} << 48));', '(u64{insn.Bits(64, 8)} << 39) | (u64{7} << 48));'),
   'lop3-predicate-refused': ('if (!bounded_lut && !insn.Bits(80, 1) && insn.Bits(87, 4) == 15 &&\n                !(opcode == 0x212', 'if (!bounded_lut && !insn.Bits(80, 1) && insn.Bits(87, 4) == 15 && insn.Bits(81, 3) == 7 &&\n                !(opcode == 0x212'),
 }}),
 'general-texture-sample': ('Native 3D explicit*,Native general texture*,Native TEX*', {L: {
   'tex-general-disabled': ('if (half || dimension != 2 || lod != 3 || depth_compare || scalar == offsets ||', 'if (true || half || dimension != 2 ||'),
   'tex-non-scalar-split-four-restored': ('const u32 in_a = scalar ? 2U : coordinates;', 'const u32 in_a = scalar ? 2U : 4U;'),
   'tex-scalar-split-three': ('const u32 in_a = scalar ? 2U : coordinates;', 'const u32 in_a = scalar ? 3U : coordinates;'),
   'tex-unproved-scalar-offsets-enabled': ('if (half || dimension != 2 || lod != 3 || depth_compare || scalar == offsets ||', 'if (half || dimension != 2 || lod != 3 || depth_compare || false ||'),
   'tex-general-lod-reads-offset-value': ('if (has_lod) copy(meta++, value(next++));\n                if (offsets) copy(meta++, value(next++));', 'if (has_lod) copy(meta++, value(next + 1));\n                if (offsets) copy(meta++, value(next++));'),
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
                spec, mutations, OUT / (family + '-' + Path(file).stem), 'S10 ' + family + ' ' + file, sel,
                warnings=['-w', '-DFMT_HEADER_ONLY'], extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
                link_args=[*[str(p) for p in sorted((IR / 'obj').glob('*.o'))], '-Wl,--unresolved-symbols=ignore-all'])
            if code: raise SystemExit(code)
