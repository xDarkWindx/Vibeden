# SPDX-License-Identifier: GPL-3.0-or-later
"""S15 per-family sensitivity (docs/native-shader-gaps.md S15) on the shared assertion-only executor; production headers are never edited.

Usage: python3 s15_mutants.py [family-or-mutation-name...]  (run ir_suite.sh once first for the objects)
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
OUT = Path(os.environ.get('NATIVE_S15_MUTANTS_OUT', '/tmp/native-s15-mutants'))
L = 'lower_to_maxwell.h'
# family -> (catch2 spec, {file: {mutation: (old, new)}})
FAMILIES = {
 # A1: ATOMS.POPC.INC with an aligned immediate offset and no stride.
 'a1-shared-increment-offset': ('Native shared increment keeps*,Native histogram shared increment*', {L: {
   'a1-offset-refused': ("            if (dest != 255 || (insn.words[1] & 0xffU) || (insn.words[2] & ~0xc000U) != 0x0d00003f ||", "            if (dest != 255 || insn.words[1] || (insn.words[2] & ~0xc000U) != 0x0d00003f ||"),
   'a1-offset-dropped': ("                (u64{offset >> 2} << 30));\n            break;\n        }\n        case 0x38c:", "                (u64{0} << 30));\n            break;\n        }\n        case 0x38c:"),
   'a1-offset-not-scaled': ("                (u64{offset >> 2} << 30));\n            break;\n        }\n        case 0x38c:", "                (u64{offset} << 30));\n            break;\n        }\n        case 0x38c:"),
   'a1-misaligned-accepted': ("                (offset & 3) || (offset && stride))\n                return fail(index, \"native shared increment mode\");", "                (offset && stride))\n                return fail(index, \"native shared increment mode\");"),
   'a1-offset-with-stride-accepted': ("                (offset & 3) || (offset && stride))\n                return fail(index, \"native shared increment mode\");", "                (offset & 3))\n                return fail(index, \"native shared increment mode\");"),
 }}),
 # A2: AST in the register pressure table (shadowed data registers), S9-B1 kept.
 'a2-attribute-store-shadow': ('Native attribute stores shadow*,Native attribute loads refuse*', {'register_pressure.h': {
   'a2-ast-not-in-table': ("    case 0x322:\n        operand(32, input.Bits(74, 2) + 1); operand(24); operand(64); break;\n", ""),
   'a2-data-field-wrong': ("    case 0x322:\n        operand(32, input.Bits(74, 2) + 1);", "    case 0x322:\n        operand(16, input.Bits(74, 2) + 1);"),
   'a2-one-component': ("    case 0x322:\n        operand(32, input.Bits(74, 2) + 1);", "    case 0x322:\n        operand(32, 1);"),
   'a2-quartet-crossing-accepted': ("        if (count > 1 && reg + count > reserved && reg / 4 != (reg + count - 1) / 4) {", "        if (count > 1 && reg + count > reserved && reg / 4 != (reg + count - 1) / 4 && input.Bits(0, 12) != 0x322) {"),
 }}),
 # B1 (S15.7): FSWZADD 0xeb as the negation of 0xd7, guarded and counted.
 'b1-swizzled-add-moves': ('Native swizzled add*', {L: {
   'b1-no-negation': ("                emit(0x0400000000000000ULL | predicate | dest | (u64{dest} << 8) | (u64{0x80000000} << 20) | (u64{2} << 53));\n                ++result.relaxed_swizzled_moves;", "                ++result.relaxed_swizzled_moves;"),
   'b1-complement-byte': ("swizzle == 0x5a ? 0xa5U : 0xd7U;", "swizzle == 0x5a ? 0xa5U : 0x14U;"),
   'b1-raw-byte-negated': ("swizzle == 0x5a ? 0xa5U : 0xd7U;", "swizzle == 0x5a ? 0xa5U : 0xebU;"),
   'b1-flip-unguarded': ("                emit(0x0400000000000000ULL | predicate | dest | (u64{dest} << 8) | (u64{0x80000000} << 20) | (u64{2} << 53));", "                emit(0x0400000000000000ULL | (u64{7} << 16) | dest | (u64{dest} << 8) | (u64{0x80000000} << 20) | (u64{2} << 53));"),
   'b1-not-counted': ("                ++result.relaxed_swizzled_moves;\n", ""),
   'b1-refused': ("if ((swizzle != 0x66 && swizzle != 0x5a && swizzle != 0xeb) || insn.words[2] > 255)", "if ((swizzle != 0x66 && swizzle != 0x5a) || insn.words[2] > 255)"),
   'b1-any-byte-accepted': ("if ((swizzle != 0x66 && swizzle != 0x5a && swizzle != 0xeb) || insn.words[2] > 255)", "if (insn.words[2] > 255)"),
 }}),
 # B2a (S15.5, S15.8): a run of guarded moves between the BREAK and the exit branch.
 'b2a-break-move-run': ('Native cancellation accepts a run*,Native cancellation refuses a run*', {L: {
   'b2a-guard-ignored': ("                if (!guarded_move(move) || move.Bits(12, 4) != native_predicate) break;", "                if (!guarded_move(move)) break;"),
   'b2a-any-opcode': ("                if (!guarded_move(move) || move.Bits(12, 4) != native_predicate) break;", "                if ((move.Bits(0, 12) == 0x947 || move.Bits(0, 12) == 0x941) || move.Bits(12, 4) != native_predicate) break;"),
   'b2a-no-limit': ("                if (moves == max_moves) return false;\n", ""),
   'b2a-one-move-only': ("                if (moves == max_moves) return false;", "                if (moves == 1) break;"),
   'b2a-0x802-not-listed': ("return ((op == 0x202 || op == 0x802) && move.words[2] == 0xf00) ||", "return (op == 0x202 && move.words[2] == 0xf00) ||"),
   'b2a-0x202-any-form': ("return ((op == 0x202 || op == 0x802) && move.words[2] == 0xf00) ||", "return (op == 0x202 || (op == 0x802 && move.words[2] == 0xf00)) ||"),
 }}),
 # S15.58 item 2 (S15.60): SHF.R.U64 low word of the funnel, register shift (0x219) and uniform immediate (0x899).
 'funnel-low-word': ('Native 64-bit funnel right shift by a register*,Native uniform 64-bit funnel right shift*', {L: {
   'funnel-no-high-left-part': ("            emit(MaxwellShift::LopRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) |", "            emit(MaxwellShift::LopRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |"),
   'funnel-complement-not-negated': ("(u64{shift} << 20) |\n                 (u64{1} << 48)); // 32 - shift", "(u64{shift} << 20) |\n                 (u64{0} << 48)); // 32 - shift"),
   'funnel-high-right-off-by-one': ("(u64{0xffffffe0U} << 20)); // shift - 32", "(u64{0xffffffe1U} << 20)); // shift - 32"),
   'funnel-target-early': ("            emit(MaxwellShift::ShrRegister | predicate | ScratchA | (u64{low} << 8) | (u64{shift} << 20));", "            emit(MaxwellShift::ShrRegister | predicate | target | (u64{low} << 8) | (u64{shift} << 20));\n            emit(MaxwellShift::ShrRegister | predicate | ScratchA | (u64{low} << 8) | (u64{shift} << 20));"),
   'funnel-register-form-refused': ("            if (opcode == 0x219 && insn.words[1] <= 255 && (insn.words[2] & ~0xffU) == 0x00001200U) {", "            if (false) {"),
   'funnel-uniform-form-refused': ("            if (insn.words[2] == (0x08001200U | high) && dst != 63) {", "            if (false) {"),
 }}),
 # S15.63 item 2: USHF.L.U32.HI with an immediate high word (0x499) and UPOPC (0x2bf), Fritchii 4f5c531.
 'uniform-shift-popc': ('Native uniform shift of an immediate high word*', {L: {
   'ushf-wrap-dropped': ("                 (u64{insn.Bits(75, 1)} << 39));\n            break;\n        }\n        case 0x419:", "                 (u64{0} << 39));\n            break;\n        }\n        case 0x419:"),
   'ushf-shift-as-value': ("            emit(MaxwellShift::ShlRegister | predicate | target | (u64{ScratchA} << 8) | (u64{shift} << 20) |", "            emit(MaxwellShift::ShlRegister | predicate | target | (u64{shift} << 8) | (u64{ScratchA} << 20) |"),
   'ushf-urz-destination-accepted': ("                target == ~0U || target == 255 || shift == ~0U)\n                return fail(index, \"native uniform immediate high-word shift mode\");", "                target == ~0U || shift == ~0U)\n                return fail(index, \"native uniform immediate high-word shift mode\");"),
   'upopc-invert-dropped': ("            emit(0x5c08000000000000ULL | predicate | target | (u64{source} << 20) | (u64{insn.Bits(63, 1)} << 40));\n            break;\n        }\n        case 0x309:", "            emit(0x5c08000000000000ULL | predicate | target | (u64{source} << 20));\n            break;\n        }\n        case 0x309:"),
   'upopc-refused': ("        case 0x2bf: { // UPOPC", "        case 0x2bf: { return fail(index, \"x\"); // UPOPC"),
 }}),
 # S16: MOV (0x202), I2FP (0x245) and ISETP (0x20c) in the register pressure table, Fritchii 4f5c531.
 'shadow-mov-i2fp-isetp': ('Native MOV I2FP and ISETP shadow*', {'register_pressure.h': {
   'mov-not-shadowed': ("    case 0x308: case 0x202: case 0x245: operand(16); operand(32); break;", "    case 0x308: case 0x245: operand(16); operand(32); break;"),
   'i2fp-not-shadowed': ("    case 0x308: case 0x202: case 0x245: operand(16); operand(32); break;", "    case 0x308: case 0x202: operand(16); operand(32); break;"),
   'isetp-not-shadowed': ("    case 0x20c: operand(24); operand(32); break;\n", ""),
   'isetp-source-a-dropped': ("    case 0x20c: operand(24); operand(32); break;", "    case 0x20c: operand(32); break;"),
 }}),
 # S16: USEL (0x887) and UISETP (0x88c) under a uniform guard, Fritchii 4f5c531.
 'uniform-guard': ('Native uniform select and uniform comparison take a uniform guard*', {L: {
   'usel-guard-refused': ("            if (condition > 6 || target == ~0U || a == ~0U || b == ~0U || guard == 15 ||", "            if (condition > 6 || target == ~0U || a == ~0U || b == ~0U || guard != 7 ||"),
   'usel-guard-dropped': ("            emit(0x5ca0000000000000ULL | (u64{guard == 7 ? 7U : (guard & 8) | guard_slot} << 16) | target |", "            emit(0x5ca0000000000000ULL | (u64{7} << 16) | target |"),
   'usel-guard-not-loaded': ("            const u32 mask = (1U << temporary) | (guard != 7 ? 1U << guard_slot : 0U);", "            const u32 mask = 1U << temporary;"),
   'usel-immediate-guest-guarded': ("            if (opcode == 0x887) emit(0x0100000000000000ULL | (u64{7} << 16) | 252 | (u64{15} << 12) | (u64{insn.words[1]} << 20));", "            if (opcode == 0x887) mov_imm(252, insn.words[1]);"),
   'usel-never-guard-accepted': ("            if (condition > 6 || target == ~0U || a == ~0U || b == ~0U || guard == 15 ||", "            if (condition > 6 || target == ~0U || a == ~0U || b == ~0U ||"),
   'uisetp-guard-refused': ("                native_predicate == 15 || a == ~0U || b == ~0U)\n                return fail(index, \"native uniform comparison mode\");", "                native_predicate != 7 || a == ~0U || b == ~0U)\n                return fail(index, \"native uniform comparison mode\");"),
   'uisetp-guard-dropped': ("            emit(0x5b60000000000000ULL | (u64{guard} << 16) | 7 | (u64{temporary} << 3) |", "            emit(0x5b60000000000000ULL | (u64{7} << 16) | 7 | (u64{temporary} << 3) |"),
   'uisetp-immediate-guest-guarded': ("            if (opcode == 0x88c) emit(0x0100000000000000ULL | (u64{7} << 16) | 252 | (u64{15} << 12) | (u64{insn.words[1]} << 20));", "            if (opcode == 0x88c) mov_imm(252, insn.words[1]);"),
 }}),
 # S16: SEL with a uniform second source (0xc07), Fritchii 4f5c531.
 'uniform-select-source': ('Native SEL with a uniform second source*', {L: {
   'sel-uniform-refused': ("        case 0x207: case 0x807: case 0xa07: case 0xc07:", "        case 0x207: case 0x807: case 0xa07:"),
   'sel-uniform-outside-bank': ("        uses_uniform_bank |= op == 0xc07; // S16", "        uses_uniform_bank |= false; // S16"),
 }}),
 # S16: ULOP3 (0x292) with a uniform predicate output and a uniform guard, Fritchii 4f5c531.
 'uniform-logic': ('Native uniform logic writes a uniform predicate*', {L: {
   'ulop3-output-refused': ("        if (opcode == 0x292 && (insn.Bits(40, 24) || insn.Bits(80, 1) ||", "        if (opcode == 0x292 && (insn.Bits(40, 24) || insn.Bits(80, 1) || insn.Bits(81, 3) != 7 ||"),
   'ulop3-output-not-banked': ("            (original_opcode == 0x292 && insn.Bits(81, 3) != 7);", "            false;"),
   'ulop3-guard-refused': ("        if (opcode == 0x292 && (insn.Bits(40, 24) || insn.Bits(80, 1) ||", "        if (opcode == 0x292 && (insn.Bits(12, 4) != 7 || insn.Bits(40, 24) || insn.Bits(80, 1) ||"),
   'ulop3-guard-as-guest': ("original_opcode == 0x891 || original_opcode == 0x890 || original_opcode == 0x290 ||\n            original_opcode == 0x292);", "original_opcode == 0x891 || original_opcode == 0x890 || original_opcode == 0x290);"),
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
                spec, mutations, OUT / (family + '-' + Path(file).stem), 'S15 ' + family + ' ' + file, sel,
                warnings=['-w', '-DFMT_HEADER_ONLY'], extra_includes=[IR / 'fmtinc', IR / 'spvinc'], compile_args=['-O0', '-g0'],
                link_args=[*[str(p) for p in sorted((IR / 'obj').glob('*.o'))], '-Wl,--unresolved-symbols=ignore-all'])
            if code: raise SystemExit(code)
