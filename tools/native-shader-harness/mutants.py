# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/history/native-shader-gaps-record.md S1 (RED type) on the shared executor
(tools/common/header_mutants.py): only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2.
The RED form lives in lowering/memory.h since the restructure (4dca86f8, docs/native-shader-gaps.md S16.10); the
patterns follow it there (S16.27, S16.28)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
sys.path.insert(0, str(HERE))
import extract  # noqa: E402
import header_mutants  # noqa: E402

TMP = Path(os.environ.get("TMPDIR", "/tmp"))
OUT = Path(os.environ.get("NATIVE_MUTANTS_OUT", TMP / "native-shader-mutants"))
GEN = Path(os.environ.get("NATIVE_MUTANTS_GEN", TMP / "native-shader-mutants-gen"))
HEADER_REL = "shader_recompiler/frontend/ampere/lowering/memory.h"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The type is read and checked but not placed in the Maxwell word (F32/S32 become U32).
    "ignore-type": ("(u64{red_type} << 20) | ", ""),
    # Any type passes the check (U64, F16x2, ... are translated as if supported).
    "accept-any-type": ("if (!red_supported)", "if (false)"),
    # F32 accepts every operation, not only ADD.
    "f32-any-operation": ("(red_type == 3 && red_operation == 0);", "red_type == 3;"),
    # S32 INC/DEC accepted again (the S1.3 blocker).
    "s32-inc-dec-accepted": ("(red_type == 1 && red_operation != 3 && red_operation != 4)", "red_type == 1"),
    # The uniform-pointer path looks at the unmasked word, so the logged F32 instruction is rejected.
    "uniform-path-unmasked": ("if ((red_flags & ~(0xffU | 0x03800000U)) == 0x0c10e100 && address == 255",
                              "if ((ctx.insn.words[2] & ~(0xffU | 0x03800000U)) == 0x0c10e100 && address == 255"),
    # The register-pointer path looks at the unmasked word, so S32/F32 are rejected there.
    "register-path-unmasked": ("} else if ((red_flags & ~0x03800000U) != 0x0010e100 ||",
                               "} else if ((ctx.insn.words[2] & ~0x03800000U) != 0x0010e100 ||"),
}

if __name__ == "__main__":
    GEN.mkdir(parents=True, exist_ok=True)
    test = GEN / "pure_lowering.cpp"
    extract.build(test)
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / HEADER_REL, HEADER_REL, test, "[red-type]", MUTATIONS,
                                 OUT, "native-shader (RED type) mutants", sys.argv[1:],
                                 warnings=["-Wall"]))  # the production header is not -Werror clean on GCC
