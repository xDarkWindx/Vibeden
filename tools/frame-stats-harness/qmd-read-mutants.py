# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for experiment QR-1 (policy qmd_read): the pure choice of reads, comparison and counters of
src/video_core/qmd_read.h. Mutates a COPY of the header, builds src/tests/video_core/qmd_read.cpp against it and runs
every [qmd-read] case alone through the shared Catch2 executor (tools/common/header_mutants.py). Only a normal
CHECK/REQUIRE failure kills a mutant."""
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
    "flush-reads-direct": ("    case Mode::Flush:\n    default:\n        return {false, true, false, false};", "    case Mode::Flush:\n    default:\n        return {true, true, false, false};"),
    "direct-also-flushes": ("        return {true, false, false, true};", "        return {true, true, false, true};"),
    "direct-uses-flush": ("        return {true, false, false, true};", "        return {true, false, false, false};"),
    "verify-no-compare": ("        return {true, true, true, false};", "        return {true, true, false, false};"),
    "verify-uses-direct": ("        return {true, true, true, false};", "        return {true, true, true, true};"),
    "diff-skips-last-word": ("    for (std::size_t i = 0; i < a.size(); ++i) {\n        mask |=", "    for (std::size_t i = 0; i + 1 < a.size(); ++i) {\n        mask |="),
    "diff-skips-first-word": ("    for (std::size_t i = 0; i < a.size(); ++i) {\n        mask |=", "    for (std::size_t i = 1; i < a.size(); ++i) {\n        mask |="),
    "fetch-flush-counts": ("    if (!plan.read_direct) {\n        flush(out);\n        return;\n    }\n    counters.reads.fetch_add(1, std::memory_order_relaxed);", "    counters.reads.fetch_add(1, std::memory_order_relaxed);\n    if (!plan.read_direct) {\n        flush(out);\n        return;\n    }"),
    "fetch-direct-no-count": ("    counters.reads.fetch_add(1, std::memory_order_relaxed);\n    if (!plan.compare) {", "    if (!plan.compare) {"),
    "fetch-verify-uses-direct": ("    direct(other);\n    flush(out);", "    flush(other);\n    direct(out);"),
    "fetch-modified-uncounted": ("        counters.region_modified.fetch_add(1, std::memory_order_relaxed);", "        (void)counters;"),
    "fetch-words-as-reads": ("static_cast<std::uint64_t>(std::popcount(mask))", "std::uint64_t{1}"),
    "fetch-log-all": ("counters.mismatched_total.fetch_add(1, std::memory_order_relaxed) < kLoggedDifferences", "counters.mismatched_total.fetch_add(1, std::memory_order_relaxed) < 1000"),
    "fetch-log-none": ("counters.mismatched_total.fetch_add(1, std::memory_order_relaxed) < kLoggedDifferences", "counters.mismatched_total.fetch_add(1, std::memory_order_relaxed) < 0"),
    "fetch-mismatch-uncounted": ("        counters.mismatched_reads.fetch_add(1, std::memory_order_relaxed);", "        (void)counters;"),
    "take-resets-total": ("c.mismatched_total.load(std::memory_order_relaxed)", "take(c.mismatched_total)"),
    "take-keeps": ("return {take(c.reads),", "return {c.reads.load(std::memory_order_relaxed),"),
    "wordlist-offset": ("text += std::to_string(std::countr_zero(rest));", "text += std::to_string(std::countr_zero(rest) + 1);"),
    "line-verify-fields-always": ("    if (mode == Mode::Verify) {\n        out <<", "    if (mode != Mode::Flush) {\n        out <<"),
    "line-mismatch-as-reads": ("<< rate(t.mismatched_reads) << \"/s, \"", "<< rate(t.reads) << \"/s, \""),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/qmd_read.h", TEST, "[qmd-read]", MUTATIONS, OUT,
                                 "qmd-read mutants", sys.argv[1:]))
