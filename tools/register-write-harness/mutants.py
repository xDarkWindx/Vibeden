# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the D3 repeat table (docs/ocarina-walk-design.md 9.3) on the shared executor
(tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2.

Usage: python3 mutants.py [mutation-name...]"""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("REGISTER_WRITE_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "register-write-mutants"))
REL = "video_core/register_write_stats.h"
MUTATIONS = {
    "ties-go-to-higher": ("count <= top.back().repeats", "count < top.back().repeats"),
    "bubble-stops-at-once": ("while (slot != top.begin() && (slot - 1)->repeats < slot->repeats) {",
                             "if (slot != top.begin() && (slot - 1)->repeats < slot->repeats) {"),
    "ties-reordered": ("(slot - 1)->repeats < slot->repeats", "(slot - 1)->repeats <= slot->repeats"),
    "zero-counts-listed": ("if (count == 0 || count <= top.back().repeats) {", "if (count < top.back().repeats) {"),
    "outside-not-counted": ("            ++outside;\n", ""),
    # Not here: "method > Methods" in NoteRepeat. Index Methods is out of the std::array (undefined behaviour); it
    # happens to land on the next member, `outside`, so no assertion tells it apart. Not proven by an assertion: the
    # ASan build of run.sh (with _GLIBCXX_ASSERTIONS) aborts on it, which fails the run (Walk-D7).
    "reset-keeps-repeats": ("        repeats.fill(0);\n", ""),
    "reset-keeps-outside": ("        outside = 0;\n    }", "    }"),
    "last-method-skipped": ("method < Methods; ++method", "method + 1 < Methods; ++method"),
}

if __name__ == "__main__":
    argv = sys.argv[1:]
    unknown = set(argv) - set(MUTATIONS)
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / REL, REL, ROOT / "src/tests/video_core/register_write_stats.cpp",
                                 "[register-writes]", MUTATIONS, OUT, "register write mutants", argv,
                                 warnings=["-Wall", "-Wextra"]))
