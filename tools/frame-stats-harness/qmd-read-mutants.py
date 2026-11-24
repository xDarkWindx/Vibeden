# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for experiment QR-1 (policy qmd_read): the pure choice of reads per mode and scope, comparison and
counters of src/video_core/qmd_read.h. Mutates a COPY of the header, builds src/tests/video_core/qmd_read.cpp against it
and runs every [qmd-read] case alone through the shared Catch2 executor (tools/common/header_mutants.py). Only a normal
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

INLINE_PLAN = "        return {scope == Scope::Inline ? Source::Registers : Source::Flush, false};"
FETCH_HEAD = "    if (mode == Mode::Flush) {\n        flush(out);\n        return;\n    }\n    ScopeCounters& count = counters[scope];\n    count.reads.fetch_add(1, std::memory_order_relaxed);\n"
# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "flush-uses-registers": ("    case Mode::Flush:\n    default:\n        return {Source::Flush, false};", "    case Mode::Flush:\n    default:\n        return {Source::Registers, false};"),
    "inline-other-reads-memory": (INLINE_PLAN, "        return {scope == Scope::Inline ? Source::Registers : Source::Memory, false};"),
    "inline-inline-flushes": (INLINE_PLAN, "        return {Source::Flush, false};"),
    "inline-all-registers": (INLINE_PLAN, "        return {Source::Registers, false};"),
    "direct-scopes-swapped": ("    const Source fast = scope == Scope::Inline ? Source::Registers : Source::Memory;", "    const Source fast = scope == Scope::Inline ? Source::Memory : Source::Registers;"),
    "direct-other-registers": ("    const Source fast = scope == Scope::Inline ? Source::Registers : Source::Memory;", "    const Source fast = Source::Registers;"),
    "direct-compares": ("    case Mode::Direct:\n        return {fast, false};", "    case Mode::Direct:\n        return {fast, true};"),
    "verify-no-compare": ("    case Mode::Verify:\n        return {fast, true};", "    case Mode::Verify:\n        return {fast, false};"),
    "diff-skips-last-word": ("    for (std::size_t i = 0; i < a.size(); ++i) {\n        mask |=", "    for (std::size_t i = 0; i + 1 < a.size(); ++i) {\n        mask |="),
    "diff-skips-first-word": ("    for (std::size_t i = 0; i < a.size(); ++i) {\n        mask |=", "    for (std::size_t i = 1; i < a.size(); ++i) {\n        mask |="),
    "fetch-flush-counts": (FETCH_HEAD, "    ScopeCounters& count = counters[scope];\n    count.reads.fetch_add(1, std::memory_order_relaxed);\n    if (mode == Mode::Flush) {\n        flush(out);\n        return;\n    }\n"),
    "fetch-reads-wrong-scope": ("    ScopeCounters& count = counters[scope];", "    ScopeCounters& count = counters[Scope::Other];"),
    "fetch-inline-other-uncounted": (FETCH_HEAD, FETCH_HEAD.replace("    count.reads.fetch_add(1, std::memory_order_relaxed);\n", "    if (plan.fast != Source::Flush) {\n        count.reads.fetch_add(1, std::memory_order_relaxed);\n    }\n")),
    "fetch-verify-uses-fast": ("    fast(other);\n    flush(out);", "    flush(other);\n    fast(out);"),
    "fetch-modified-uncounted": ("        count.region_modified.fetch_add(1, std::memory_order_relaxed);", "        (void)count;"),
    "fetch-words-as-reads": ("static_cast<std::uint64_t>(std::popcount(mask))", "std::uint64_t{1}"),
    "fetch-log-all": ("count.mismatched_total.fetch_add(1, std::memory_order_relaxed) < kLoggedDifferences", "count.mismatched_total.fetch_add(1, std::memory_order_relaxed) < 1000"),
    "fetch-log-none": ("count.mismatched_total.fetch_add(1, std::memory_order_relaxed) < kLoggedDifferences", "count.mismatched_total.fetch_add(1, std::memory_order_relaxed) < 0"),
    "fetch-log-wrong-scope": ("            on_difference(scope, mask);", "            on_difference(Scope::Other, mask);"),
    "fetch-mismatch-uncounted": ("        count.mismatched_reads.fetch_add(1, std::memory_order_relaxed);", "        (void)count;"),
    "take-resets-total": ("from.mismatched_total.load(std::memory_order_relaxed)", "take(from.mismatched_total)"),
    "take-keeps": ("t.scope[i] = {take(from.reads),", "t.scope[i] = {from.reads.load(std::memory_order_relaxed),"),
    "alarm-inline-only": ("        return scope[0].mismatched_reads != 0 || scope[1].mismatched_reads != 0;", "        return scope[0].mismatched_reads != 0;"),
    "alarm-other-only": ("        return scope[0].mismatched_reads != 0 || scope[1].mismatched_reads != 0;", "        return scope[1].mismatched_reads != 0;"),
    "wordlist-offset": ("text += std::to_string(std::countr_zero(rest));", "text += std::to_string(std::countr_zero(rest) + 1);"),
    "line-verify-fields-always": ("    if (mode == Mode::Verify) {\n        for", "    if (mode != Mode::Flush) {\n        for"),
    "line-mismatch-as-reads": ("<< rate(s.mismatched_reads) << \"/s, \"", "<< rate(s.reads) << \"/s, \""),
    "line-other-reads-as-inline": ("<< \"/s, other \" << rate(t[Scope::Other].reads)", "<< \"/s, other \" << rate(t[Scope::Inline].reads)"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/qmd_read.h", TEST, "[qmd-read]", MUTATIONS, OUT,
                                 "qmd-read mutants", sys.argv[1:]))
