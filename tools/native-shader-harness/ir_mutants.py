# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for the T1/G2 native-shader cases (docs/test-suite-health.md) on the shared executor
(tools/common/header_mutants.py): lower_to_maxwell.h is mutated, native_shader.cpp is built whole against the objects
that tools/native-shader-harness/ir_suite.sh builds, and each selected case runs alone. Only a normal CHECK/REQUIRE
failure kills a mutant; anything else is exit 2. The IR objects are rebuilt first (ir_suite.sh with NATIVE_IR_BUILD_ONLY=1); a failed build refuses the round."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

TMP = Path(os.environ.get("TMPDIR", "/tmp"))
IR = Path(os.environ.get("NATIVE_IR_OUT", TMP / "native-ir"))
OUT = Path(os.environ.get("NATIVE_IR_MUTANTS_OUT", TMP / "native-ir-mutants"))
HEADER_REL = "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
# The cases changed or added for T1/G2; comma means OR in a Catch2 spec.
SPEC = ("Native full warp*,Native scalar attribute*,Native predicated loop*,Native unsigned global*,"
        "Native mip count*,Native uniform wide immediate*,Native uniform immediate*,"
        "Native extended uniform reserve*,Native partial gathers*,Native extended integer comparison*,Native float to integer conversion applies*")

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "uniform-wide-source-high-consecutive": ("move(254, c_high);", "move(254, c == 255 ? 255 : c + 1);"),
    "uniform-wide-dest-high-consecutive": ("uniform_register(code[index].Bits(16, 8) + 1) : target + 1;", "target + 1 : target + 1;"),
    "reserve-no-retry": ("if (result.uniform_floor_needed >= floor) return result;", "return result;"),
    "reserve-shadow-not-restored": ("result.instructions.insert(result.instructions.end(), pressure.suffix.begin(), pressure.suffix.end());", "/* mutation: drop shadow restoration */"),
    # A bare WARPSYNC keeps a memory barrier instead of the NOP.
    "bare-warpsync-barrier": ("if (reached) return fail(index, \"native warp synchronization mode\");\n                emit(0x50b0000000000f00ULL | predicate);", "if (reached) return fail(index, \"native warp synchronization mode\");\n                emit(0xef98000000000000ULL | predicate | (u64{1} << 8));"),
    # A WARPSYNC that a branch reaches is accepted as bare.
    "reached-warpsync-accepted": ("if (reached) return fail(index, \"native warp synchronization mode\");", "(void)reached;"),
    # The RZ vector store emits one component only.
    "ast-rz-one-component": ("for (u32 component = 0; component < components; ++component) {\n                    emit(0xeff0000000000000ULL", "for (u32 component = 0; component < 1; ++component) {\n                    emit(0xeff0000000000000ULL"),
    # The RZ scalar stores all go to the first attribute.
    "ast-rz-same-address": ("(u64{address + component * 4} << 20) | (u64{vertex} << 39));\n                }\n                break;", "(u64{address} << 20) | (u64{vertex} << 39));\n                }\n                break;"),
    # The reduction operation field is dropped (every operation becomes ADD).
    "red-op-dropped": ("(u64{red_type} << 20) | (u64{red_operation} << 23)", "(u64{red_type} << 20)"),
    # The mip-count copy reads the wrong scratch register.
    "txq-copy-wrong-scratch": ("(u64{15} << 39) | (u64{250 + i} << 20));\n            }\n            break;\n        }\n        case 0xb69:", "(u64{15} << 39) | (u64{251 + i} << 20));\n            }\n            break;\n        }\n        case 0xb69:"),
    # A backward branch lands one instruction late, so the loop that re-enters its reconvergence opener enters the
    # instruction after it instead (the loop-back branch itself is unconditional by design: its guard moved to the BREAK).
    "backward-branch-late": ("relocations.push_back({static_cast<u32>(result.instructions.size()), target / 16});\n            emit(opcode == 0x947 ?", "relocations.push_back({static_cast<u32>(result.instructions.size()), target / 16 + (target < s64{index} * 16 ? 1 : 0)});\n            emit(opcode == 0x947 ?"),
    # S3: UIMAD.WIDE.U32 with an immediate (0x8a5) is no longer rewritten to the vector form.
    "uimad-imm-not-lowered": ("opcode == 0x290 || opcode == 0x292 || opcode == 0x8a5) {\n            const u32 dst", "opcode == 0x290 || opcode == 0x292) {\n            const u32 dst"),
    # S3: it is rewritten to the register form (0x225) instead of the immediate form (0x825).
    "uimad-imm-register-form": ("opcode == 0x8a5 ? 0x825 : 0x210;", "opcode == 0x8a5 ? 0x225 : 0x210;"),
    # S3: a guarded 0x8a5 is accepted and the guard is read as a vector predicate.
    "uimad-imm-guard-accepted": ("            if (opcode == 0x8a5 && insn.Bits(12, 4) != 7) return fail(index, \"native uniform wide multiply mode\");\n", ""),
    # S5: UIMAD with an immediate (0x4a4) is no longer rewritten.
    "uimad4a4-not-lowered": ("opcode == 0x291 || opcode == 0x2a4 || opcode == 0x4a4 || opcode == 0x8a4 || opcode == 0x891", "opcode == 0x291 || opcode == 0x2a4 || opcode == 0x8a4 || opcode == 0x891"),
    # S5: it goes to the 0x824 path, which takes the immediate as the multiplier (the 0x8 form), not as the addend.
    "uimad4a4-immediate-multiplier": ("opcode == 0x4a4 ? 0x424 /*", "opcode == 0x4a4 ? 0x824 /*"),
    # S5: its uniform guard is read as a vector predicate.
    "uimad4a4-guard-ignored": ("original_opcode == 0x2a4 || original_opcode == 0x4a4 ||", "original_opcode == 0x2a4 ||"),
    # S5: the reserve is the flat R168 again whenever an extended uniform is named.
    "reserve-flat-168": ("(uses_extended_uniform_bank || lowest_extended_register < 216 ? lowest_extended_register :", "(uses_extended_uniform_bank || lowest_extended_register < 216 ? 168U :"),
    # S9.1 family 1 (ISETP.EX accumulation): the PSETP drops its combine operation.
    "isetp-ex-combine-dropped": ("(u64{accumulate >> 3} << 42) | (u64{combine} << 45));", "(u64{accumulate >> 3} << 42));"),
    # S9.1 family 1: the accumulator's negation is dropped.
    "isetp-ex-accumulate-negation-dropped": ("(u64{accumulate & 7} << 39) |\n                     (u64{accumulate >> 3} << 42) |", "(u64{accumulate & 7} << 39) |"),
    # S9.1 family 1: the high-word operands are swapped.
    "isetp-ex-operands-swapped": ("(u64{temporary} << 3) | (u64{a} << 8) |\n                           (u64{b} << 20) | (u64{input & 7} << 39)", "(u64{temporary} << 3) | (u64{b} << 8) |\n                           (u64{a} << 20) | (u64{input & 7} << 39)"),
    # S9.1 family 1: the second destination is not written.
    "isetp-ex-second-destination-dropped": ("predicate | destination_b | (u64{destination} << 3) |", "predicate | 7 | (u64{destination} << 3) |"),
    # S9.1 family 2 (F2I negated source): the negation is dropped.
    "f2i-negate-ignored": ("materialize(0, source, 252, absolute, negate);", "materialize(0, source, 252, absolute, false);"),
    # S9.1 family 2: absolute and negate swapped (|x| instead of -x on the plain negated form).
    "f2i-negate-swapped": ("materialize(0, source, 252, absolute, negate);", "materialize(0, source, 252, negate, absolute);"),
    # S9.1 family 2: any source-word bit is accepted.
    "f2i-modifier-mask-open": ("0xffffff00U & ~((absolute ? 0x40000000U : 0U) | (negate ? 0x80000000U : 0U))", "0x0U"),
    # S9.1 family 1: the PSETP that folds the result ignores the instruction's execution guard.
    "isetp-ex-psetp-unguarded": ("emit(0x5090000000000000ULL | predicate | destination_b | (u64{destination} << 3) |", "emit(0x5090000000070000ULL | destination_b | (u64{destination} << 3) |"),
}

if __name__ == "__main__":
    # Bring the objects up to date with the current tree first (header dependencies tracked, a failing compile stops
    # here); never link whatever happens to be on disk.
    import subprocess
    build = subprocess.run(["sh", str(HERE / "ir_suite.sh")], env={**os.environ, "NATIVE_IR_BUILD_ONLY": "1"})
    if build.returncode != 0:
        print("EXECUTOR ERROR: the IR objects do not build; no mutation result is valid", file=sys.stderr)
        sys.exit(2)
    objects = sorted(str(p) for p in (IR / "obj").glob("*.o"))
    if not objects:
        print("EXECUTOR ERROR: no IR objects after the build", file=sys.stderr)
        sys.exit(2)
    sys.exit(header_mutants.main(
        ROOT, ROOT / "src" / HEADER_REL, HEADER_REL, ROOT / "src/tests/video_core/native_shader.cpp", SPEC, MUTATIONS,
        OUT, "native-shader IR mutants", sys.argv[1:], warnings=["-w", "-DFMT_HEADER_ONLY"],
        extra_includes=[IR / "fmtinc", IR / "spvinc"], compile_args=["-O0", "-g0"],
        link_args=[*objects, "-Wl,--unresolved-symbols=ignore-all"]))
