# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/unified-memory-plan.md 4.2 (UM-1, video_core/unified_memory_eligibility.h).

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/video_core/unified_memory_eligibility.cpp against it and runs every [um-eligibility] case alone through the
shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything
else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("UM_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "unified-memory-mutants"))
HEADER = ROOT / "src/video_core/unified_memory_eligibility.h"
TEST = ROOT / "src/tests/video_core/unified_memory_eligibility.cpp"

REASON_2_AND_3 = """    if (!binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {
        return Reason::NotContiguous;
    }
    if (binding.gpu_modified) {
        return Reason::GpuModified;
    }
"""
REASON_2_AND_3_SWAPPED = """    if (binding.gpu_modified) {
        return Reason::GpuModified;
    }
    if (!binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {
        return Reason::NotContiguous;
    }
"""
REASON_1_AND_2 = """    if (!binding.has_buffer || binding.size == 0) {
        return Reason::NoBuffer;
    }
    if (!binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {
        return Reason::NotContiguous;
    }
"""
REASON_1_AND_2_SWAPPED = """    if (!binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {
        return Reason::NotContiguous;
    }
    if (!binding.has_buffer || binding.size == 0) {
        return Reason::NoBuffer;
    }
"""
REASON_4_AND_5 = """    if (ChecksAlignment(binding.kind) && IsMisaligned(binding.backing_offset, binding.min_alignment)) {
        return Reason::Misaligned;
    }
    if (at_risk()) {
        return Reason::H3Risk;
    }
"""
REASON_4_AND_5_SWAPPED = """    if (at_risk()) {
        return Reason::H3Risk;
    }
    if (ChecksAlignment(binding.kind) && IsMisaligned(binding.backing_offset, binding.min_alignment)) {
        return Reason::Misaligned;
    }
"""

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The order of the reasons.
    "order-1-and-2-swapped": (REASON_1_AND_2, REASON_1_AND_2_SWAPPED),
    "order-2-and-3-swapped": (REASON_2_AND_3, REASON_2_AND_3_SWAPPED),
    "order-4-and-5-swapped": (REASON_4_AND_5, REASON_4_AND_5_SWAPPED),
    # Each reason's condition.
    "r1-no-buffer-ignored": ("if (!binding.has_buffer || binding.size == 0) {", "if (binding.size == 0) {"),
    "r1-size-ignored": ("if (!binding.has_buffer || binding.size == 0) {", "if (!binding.has_buffer) {"),
    "r1-inverted": ("if (!binding.has_buffer || binding.size == 0) {", "if (binding.has_buffer || binding.size == 0) {"),
    "r2-contiguity-ignored": ("if (!binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {",
                              "if (CrossesBlock(binding.backing_offset, binding.size)) {"),
    "r2-contiguity-inverted": ("if (!binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {",
                               "if (binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {"),
    "r2-block-border-ignored": ("if (!binding.contiguous || CrossesBlock(binding.backing_offset, binding.size)) {",
                                "if (!binding.contiguous) {"),
    "r2-block-border-last-byte": ("(backing_offset + size - 1) / BlockBytes", "(backing_offset + size) / BlockBytes"),
    "r2-block-border-first-byte": ("backing_offset / BlockBytes != (backing_offset + size - 1)", "(backing_offset + 1) / BlockBytes != (backing_offset + size - 1)"),
    "r3-gpu-modified-inverted": ("if (binding.gpu_modified) {", "if (!binding.gpu_modified) {"),
    "r3-gpu-modified-ignored": ("if (binding.gpu_modified) {", "if (false && binding.gpu_modified) {"),
    "r4-alignment-ignored": ("if (ChecksAlignment(binding.kind) && IsMisaligned(binding.backing_offset, binding.min_alignment)) {",
                             "if (false && IsMisaligned(binding.backing_offset, binding.min_alignment)) {"),
    "r4-alignment-for-all-kinds": ("if (ChecksAlignment(binding.kind) && IsMisaligned(binding.backing_offset, binding.min_alignment)) {",
                                   "if (IsMisaligned(binding.backing_offset, binding.min_alignment)) {"),
    "r4-inverted": ("return alignment > 1 && backing_offset % alignment != 0;", "return alignment > 1 && backing_offset % alignment == 0;"),
    "r4-uses-device-address": ("IsMisaligned(binding.backing_offset, binding.min_alignment)) {\n        return Reason::Misaligned;",
                               "IsMisaligned(binding.device_addr, binding.min_alignment)) {\n        return Reason::Misaligned;"),
    "r5-risk-ignored": ("    if (at_risk()) {", "    if (false && at_risk()) {"),
    "r5-risk-inverted": ("    if (at_risk()) {", "    if (!at_risk()) {"),
    "r5-table-asked-first": ("    if (!binding.has_buffer || binding.size == 0) {\n        return Reason::NoBuffer;",
                             "    if (at_risk()) {\n        return Reason::H3Risk;\n    }\n    if (!binding.has_buffer || binding.size == 0) {\n        return Reason::NoBuffer;"),
    # The table: same frame against any frame, the collision, the cells.
    "table-risk-any-frame-on-lookup": ("if (cells[(first + i) & (Cells - 1)].risk == stamp) {", "if (cells[(first + i) & (Cells - 1)].risk != 0 && stamp != 0) {"),
    "table-use-any-frame-on-write": ("if (cell.eligible_use == stamp) {", "if (cell.eligible_use != 0) {"),
    "table-collision-any-frame": ("} else if (cell.any_use == stamp) {", "} else if (cell.any_use != 0) {"),
    "table-collision-is-no-risk": ("} else if (cell.any_use == stamp) {", "} else if (false) {"),
    "table-write-needs-no-eligible-use": ("if (cell.eligible_use == stamp) {", "if (cell.any_use == stamp) {"),
    "table-write-without-use-is-risk": ("if (cell.eligible_use == stamp) {", "if (true) {"),
    "table-risk-lost-on-eviction": ("cell.risk = risk;", "(void)risk;"),
    "table-page-not-compared": ("if (cell.page_plus_one == first + i + 1) {", "if (true) {"),
    "table-ineligible-use-is-eligible": ("                if (eligible) {", "                if (eligible || true) {"),
    "table-no-buffer-leaves-use": ("if (reason != Reason::NoBuffer) {", "if (true) {"),
    "table-use-before-decision": ("const Reason reason = Decide(binding, [&] { return AnyRisk(first, pages, stamp); });",
                                  "for (std::uint64_t i = 0; i < pages; ++i) { Claim(first + i).risk = 0; }\n        const Reason reason = Decide(binding, [&] { return AnyRisk(first, pages, stamp); });"),
    "stamp-zero-for-frame-zero": ("% 0xFFFFFFFFu) + 1;", "% 0xFFFFFFFFu);"),
    "uniform-seen-for-all-kinds": ("if (uniform && cell.uniform_seen != stamp) {", "if ((uniform || true) && cell.uniform_seen != stamp) {"),
    "uniform-seen-only-eligible": ("const bool uniform = IsUniform(binding.kind);", "const bool uniform = IsUniform(binding.kind) && reason == Reason::Eligible;"),
    "uniform-pages-counted-every-time": ("if (uniform && cell.uniform_seen != stamp) {\n                    cell.uniform_seen = stamp;\n                    ++totals.distinct_uniform_pages;\n                }",
                                         "if (uniform) {\n                    cell.uniform_seen = stamp;\n                    ++totals.distinct_uniform_pages;\n                }"),
    "uniform-write-counts-any-use": ("on_uniform |= cell.uniform_seen == stamp;", "on_uniform |= cell.any_use == stamp;"),
    "frames-not-counted": ("if (stamp != last_stamp) {", "if (false) {"),
    "frames-counted-every-note": ("if (stamp != last_stamp) {", "if (true) {"),
    # The counters.
    "unaligned-counted-before-reason-4": ("if (reason >= Reason::Misaligned && ChecksAlignment(binding.kind)) {", "if (ChecksAlignment(binding.kind)) {"),
    "unaligned-counted-for-vertex": ("if (reason >= Reason::Misaligned && ChecksAlignment(binding.kind)) {", "if (reason >= Reason::Misaligned) {"),
    "bytes-not-added": ("        kind.bytes += binding.size;", "        kind.bytes += 0;"),
    "bytes-by-reason-to-eligible": ("kind.bytes_by_reason[static_cast<std::size_t>(reason)] += binding.size;", "kind.bytes_by_reason[static_cast<std::size_t>(Reason::Eligible)] += binding.size;"),
    "reason-by-kind-swapped": ("totals.kinds[static_cast<std::size_t>(binding.kind)];", "totals.kinds[KindCount - 1 - static_cast<std::size_t>(binding.kind)];"),
    "binding-cut-not-counted": ("PagesOf(binding.device_addr, binding.size, first, pages, totals.bindings_truncated);", "std::uint64_t ignored = 0;\n        PagesOf(binding.device_addr, binding.size, first, pages, ignored);"),
    "write-cut-not-counted": ("PagesOf(device_addr, size, first, pages, totals.writes_truncated);", "std::uint64_t ignored = 0;\n        PagesOf(device_addr, size, first, pages, ignored);"),
    "cut-at-limit": ("if (pages > MaxPages) {", "if (pages >= MaxPages) {"),
    "pages-of-end-excluded": ("((addr + size - 1) >> PageBits) - first + 1", "((addr + size - 1) >> PageBits) - first"),
    "take-keeps-counters": ("return std::exchange(totals, Totals{});", "return totals;"),
    "take-clears-table": ("return std::exchange(totals, Totals{});", "cells.fill(Cell{});\n        return std::exchange(totals, Totals{});"),
    "reset-keeps-table": ("cells.fill(Cell{});\n        totals = {};", "totals = {};"),
    "reset-keeps-alignments": ("uniform_alignment = storage_alignment = 0;", ""),
    "inline-index-not-counted": ("++totals.inline_index_draws;", ""),
    "write-not-counted": ("        ++totals.writes;", ""),
    "collision-not-counted": ("totals.write_collisions += by_collision ? 1 : 0;", "(void)by_collision;"),
    # The line.
    "line-writes-not-per-second": ("Fixed(PerSecond(t.writes, seconds), 0)", "Fixed(PerSecond(t.writes, 1.0), 0)"),
    "line-uniform-writes-not-per-second": ("Fixed(PerSecond(t.writes_on_uniform, seconds), 0)", "Fixed(PerSecond(t.writes_on_uniform, 1.0), 0)"),
    "line-used-writes-wrong-field": ("Fixed(PerSecond(t.writes_on_used, seconds), 0)", "Fixed(PerSecond(t.writes, seconds), 0)"),
    "line-bindings-not-per-draw": ("per_draw(kind.bindings, 2)", "Fixed(static_cast<double>(kind.bindings), 2)"),
    "line-bytes-not-per-draw": ("per_draw(kind.bytes, 0)", "Fixed(static_cast<double>(kind.bytes), 0)"),
    "line-eligible-bytes-wrong-field": ("percent(kind.bytes_by_reason[static_cast<std::size_t>(Reason::Eligible)], kind.bytes)", "percent(by(Reason::Eligible), kind.bindings)"),
    "line-reasons-swapped": ("percent(by(Reason::NoBuffer), kind.bindings)", "percent(by(Reason::GpuModified), kind.bindings)"),
    "line-alignments-swapped": ("percent(kind.unaligned[0], kind.bindings) +", "percent(kind.unaligned[2], kind.bindings) +"),
    "line-distinct-per-draw": ("Fixed(Ratio(t.distinct_uniform_pages, t.frames), 1)", "Fixed(Ratio(t.distinct_uniform_pages, draws), 1)"),
    "line-alignments-swapped-args": ("std::to_string(uniform_alignment) + \" B, storage \" +\n            std::to_string(storage_alignment)", "std::to_string(storage_alignment) + \" B, storage \" +\n            std::to_string(uniform_alignment)"),
    "line-no-inline-index": ("std::to_string(t.inline_index_draws)", "std::to_string(t.bindings_truncated)"),
}



if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/unified_memory_eligibility.h", TEST, "[um-eligibility]",
                                 MUTATIONS, OUT, "unified-memory mutants", sys.argv[1:]))
