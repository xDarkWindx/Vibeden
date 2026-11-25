# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for the inline_upload_runs experiment (docs/draw-path-plan.md 32.199): the pure decisions, page test,
counters and line of src/video_core/inline_upload_runs.h. Mutates a COPY of the header, builds
src/tests/video_core/inline_upload_runs.cpp against it and runs every [inline-upload-runs] case alone through the shared
Catch2 executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("INLINE_UPLOAD_RUNS_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "inline-upload-runs-mutants"))
HEADER = ROOT / "src/video_core/inline_upload_runs.h"
TEST = ROOT / "src/tests/video_core/inline_upload_runs.cpp"

CONTINUES = "    return next.published && next.method && next.direct && !next.quiet && next.index == method;"
HOLD_GUARD = "    if (!flushes_as_it_goes || flushed_offset > write_offset || write_offset >= copy_size) {"
HOLD_PAGE = "    return (dest + flushed_offset) / kPageSize == (dest + next_end - 1) / kPageSize;"
# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "continues-unpublished": (CONTINUES, CONTINUES.replace("next.published && ", "")),
    "continues-any-kind": (CONTINUES, CONTINUES.replace("next.method && ", "")),
    "continues-not-direct": (CONTINUES, CONTINUES.replace("next.direct && ", "")),
    "continues-quiet": (CONTINUES, CONTINUES.replace("!next.quiet && ", "")),
    "continues-any-later-method": (CONTINUES, CONTINUES.replace("next.index == method", "next.index >= method")),
    "hold-any-upload": (HOLD_GUARD, HOLD_GUARD.replace("!flushes_as_it_goes || ", "(!flushes_as_it_goes && write_offset > copy_size) || ")),
    "hold-flushed-past": (HOLD_GUARD, HOLD_GUARD.replace("flushed_offset > write_offset || ", "")),
    "hold-past-end": (HOLD_GUARD, HOLD_GUARD.replace(" || write_offset >= copy_size", "")),
    "hold-next-empty": ("    if (after == copy_size) {", "    if (after > copy_size) {"),
    "hold-next-word-ignored": (HOLD_PAGE, "    return (dest + flushed_offset) / kPageSize == (dest + next_end - 5) / kPageSize;"),
    "hold-from-write-offset": (HOLD_PAGE, "    return (dest + write_offset) / kPageSize == (dest + next_end - 1) / kPageSize;"),
    "hold-end-exclusive": (HOLD_PAGE, "    return (dest + flushed_offset) / kPageSize == (dest + next_end) / kPageSize;"),
    "hold-full-word": ("    const std::uint32_t next_end = after + (std::min)(4U, copy_size - after);", "    const std::uint32_t next_end = after + 4U;"),
    "hold-page-ignored": (HOLD_PAGE, "    return (dest + flushed_offset) / kPageSize <= (dest + next_end - 1) / kPageSize;"),
    "page-size": ("inline constexpr std::uint64_t kPageSize = 0x1000;", "inline constexpr std::uint64_t kPageSize = 0x10000;"),
    "cross-empty": ("    return size != 0 && address / kPageSize", "    return address / kPageSize"),
    "cross-end-exclusive": ("(address + size - 1) / kPageSize;", "(address + size) / kPageSize;"),
    "flush-no-held-counts": ("    if (held == 0) {\n        return false;\n    }\n    if (rates) {", "    if (held > 1000000) {\n        return false;\n    }\n    if (rates) {"),
    "flush-rates-ignored": ("    if (rates) {\n        c.runs.fetch_add", "    if (rates || held != 0) {\n        c.runs.fetch_add"),
    "flush-crossed-uncounted": ("    c.crossed.fetch_add(1, std::memory_order_relaxed);", "    (void)c;"),
    "flush-log-all": ("    return c.alarms_total.fetch_add(1, std::memory_order_relaxed) < kLoggedAlarms;\n}\n\n/// Upload::State at a new", "    return c.alarms_total.fetch_add(1, std::memory_order_relaxed) < 1000;\n}\n\n/// Upload::State at a new"),
    "dropped-counts-holds": ("    c.dropped.fetch_add(held, std::memory_order_relaxed);", "    c.dropped.fetch_add(1, std::memory_order_relaxed);"),
    "dropped-zero-counts": ("    if (held == 0) {\n        return false;\n    }\n    c.dropped", "    c.dropped"),
    "dropped-log-none": ("    c.dropped.fetch_add(held, std::memory_order_relaxed);\n    return c.alarms_total.fetch_add(1, std::memory_order_relaxed) < kLoggedAlarms;", "    c.dropped.fetch_add(held, std::memory_order_relaxed);\n    return c.alarms_total.fetch_add(1, std::memory_order_relaxed) == ~std::uint64_t{0};"),
    "alarm-crossed-only": ("        return crossed != 0 || dropped != 0;", "        return crossed != 0;"),
    "alarm-dropped-only": ("        return crossed != 0 || dropped != 0;", "        return dropped != 0;"),
    "take-resets-total": ("    t.alarms_total = c.alarms_total.load(std::memory_order_relaxed);", "    t.alarms_total = take(c.alarms_total);"),
    "take-keeps-held": ("    t.held = take(c.held);", "    t.held = c.held.load(std::memory_order_relaxed);"),
    "take-drops-page-or-end": ("    t.page_or_end = take(c.page_or_end);", "    t.page_or_end = 0;"),
    "line-mode-name": ("    return mode == Mode::Run ? \"run\" : \"word\";", "    return mode == Mode::Run ? \"word\" : \"run\";"),
    "line-words-per-run-held-only": ("static_cast<double>(t.held + t.runs) / static_cast<double>(t.runs)", "static_cast<double>(t.held) / static_cast<double>(t.runs)"),
    "line-bytes-as-uploads": ("<< rate(t.bytes) << \" bytes/s", "<< rate(t.uploads) << \" bytes/s"),
    "line-dropped-as-crossed": ("<< \", held words dropped (must be 0) \" << t.dropped", "<< \", held words dropped (must be 0) \" << t.crossed"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/inline_upload_runs.h", TEST, "[inline-upload-runs]",
                                 MUTATIONS, OUT, "inline-upload-runs mutants", sys.argv[1:]))
