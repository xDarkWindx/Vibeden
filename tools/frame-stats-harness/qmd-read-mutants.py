# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for experiment QR-1 (qmd_read=inline, always on): the pure choice of read per scope and the counters of
src/video_core/qmd_read.h. Mutates a COPY of the header, builds src/tests/video_core/qmd_read.cpp against it and runs every
[qmd-read] case alone through the shared Catch2 executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure
kills a mutant."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("QMD_READ_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "qmd-read-mutants"))
HEADER = ROOT / "src/video_core/qmd_read.h"
TEST = ROOT / "src/tests/video_core/qmd_read.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "inline-flushes": ("    if (scope == Scope::Inline) {\n        registers(out);", "    if (scope == Scope::Other) {\n        registers(out);"),
    "other-reads-registers": ("    flush(out);\n}", "    (void)flush;\n    registers(out);\n}"),
    "all-flush": ("    if (scope == Scope::Inline) {\n        registers(out);\n        return;\n    }\n", "    (void)registers;\n"),
    "fetch-reads-wrong-scope": ("    counters[scope].fetch_add(1, std::memory_order_relaxed);", "    counters[Scope::Other].fetch_add(1, std::memory_order_relaxed);"),
    "fetch-uncounted": ("    counters[scope].fetch_add(1, std::memory_order_relaxed);\n", "    (void)counters;\n"),
    "take-keeps": ("t.reads[i] = c.reads[i].exchange(0, std::memory_order_relaxed);", "t.reads[i] = c.reads[i].load(std::memory_order_relaxed);"),
    "line-other-reads-as-inline": ("<< rate(t[Scope::Other]) << \"/s\"", "<< rate(t[Scope::Inline]) << \"/s\""),
    "line-inline-reads-as-other": ("reads inline \" << rate(t[Scope::Inline])", "reads inline \" << rate(t[Scope::Other])"),
    "scope-name-swapped": ("return scope == Scope::Inline ? \"inline\" : \"other\";", "return scope == Scope::Inline ? \"other\" : \"inline\";"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/qmd_read.h", TEST, "[qmd-read]", MUTATIONS, OUT,
                                 "qmd-read mutants", sys.argv[1:]))
