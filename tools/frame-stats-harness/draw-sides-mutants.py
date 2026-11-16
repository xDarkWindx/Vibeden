# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 24 (PD-0, the sides tracker of a draw).

Mutates a COPY of src/video_core/draw_sides.h (the copy precedes src/ on the include path; the source is never touched),
builds src/tests/video_core/draw_sides.cpp against it and runs every [draw-sides] case alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("DRAW_SIDES_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "draw-sides-mutants"))
HEADER = ROOT / "src/video_core/draw_sides.h"
TEST = ROOT / "src/tests/video_core/draw_sides.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The verdict.
    "verdict-always-splittable": ("        if (scratch.mask == 0) {\n            ++totals.splittable;",
                                  "        if (true) {\n            ++totals.splittable;"),
    "first-reason-is-last": ("        if (scratch.mask == 0) {\n            scratch.first = static_cast<std::size_t>(reason);",
                             "        if (true) {\n            scratch.first = static_cast<std::size_t>(reason);"),
    "any-reason-not-counted": ("                ++totals.any_reason[reason];", ""),
    "without-interleave-is-without-any": ("if ((scratch.mask & ~interleave_bit) == 0) {",
                                        "if ((scratch.mask & ~interleave_bit) == 0 && scratch.mask == 0) {"),
    # The crossings.
    "buffer-entry-from-buffer": ("            if (side == Side::Texture) {\n                Cross(Reason::BufferCacheFromTexture, site);",
                                 "            if (side == Side::Buffer) {\n                Cross(Reason::BufferCacheFromTexture, site);"),
    "texture-entry-from-texture": ("            if (side == Side::Buffer) {\n                Cross(Reason::TextureCacheFromBuffer, site);",
                                   "            if (side == Side::Texture) {\n                Cross(Reason::TextureCacheFromBuffer, site);"),
    "mixed-buffer-entry-ignored": ("            } else if (side == Side::Mixed) {\n                CrossMixed(site);\n            }\n            break;\n        case Kind::TextureCache:",
                                   "            }\n            break;\n        case Kind::TextureCache:"),
    "mixed-names-the-probe": ("Cross(Reason::MixedStatement, scratch.statement != Site::None ? scratch.statement : site);",
                              "Cross(Reason::MixedStatement, site);"),
    "shared-write-always-mixed": ("        case Kind::SharedWrite:\n            if (side == Side::Mixed) {",
                                  "        case Kind::SharedWrite:\n            if (true) {"),
    "own-write-is-a-crossing": ("        case Kind::OwnWrite:\n            ++totals.noted_sites[static_cast<std::size_t>(site)];",
                                "        case Kind::OwnWrite:\n            Cross(Reason::SharedStateWrite, site);"),
    "scheduler-record-as-other": ("            if (site == Site::SchedRecord) {", "            if (false) {"),
    # The descriptor queue.
    "interleave-at-two-runs": ("if (++scratch.queue_runs == 3) {", "if (++scratch.queue_runs == 2) {"),
    "interleave-never": ("        if (side != scratch.queue_last) {", "        if (false) {"),
    "entries-count-calls": ("        totals.entries[Index(side)] += count;", "        totals.entries[Index(side)] += 1 + 0 * count;"),
    # The staging pool.
    "pool-one-side-is-enough": ("(scratch.pool_sides & both) == both &&", "(scratch.pool_sides & both) != 0 &&"),
    "pool-crossing-every-use": ("&& !scratch.pool_crossed) {", ") {"),
    # Time and counts by side and path.
    "ticks-all-to-neither": ("            Totals_().ticks[Index(current_side)] += now - scratch.last;",
                             "            Totals_().ticks[Index(Side::None)] += now - scratch.last;"),
    "last-span-not-charged": ("        Charge(now);\n        PathTotals& totals = window.path",
                              "        Charge(scratch.last + 0 * now);\n        PathTotals& totals = window.path"),
    "reads-all-to-texture": ("++Totals_().guest_reads[Index(current_side)];", "++Totals_().guest_reads[Index(Side::Texture)];"),
    "paths-merged": ("        return window.path[static_cast<std::size_t>(scratch.path)];", "        return window.path[0];"),
    "take-keeps-window": ("        window = Totals{};\n        return taken;", "        return taken;"),
    "end-keeps-side": ("        scratch.active = false;\n        current_side = Side::None;", "        scratch.active = false;"),
    "side-not-thread-local": ("inline thread_local Side current_side{Side::None};", "inline Side current_side{Side::None};"),
    # The line.
    "top-sites-least-first": ("a.first != b.first ? a.first > b.first : a.second < b.second", "a.first != b.first ? a.first < b.first : a.second < b.second"),
    "times-times-ticks": ("static_cast<double>(p.ticks[Index(side)]) / ticks_per_us /", "static_cast<double>(p.ticks[Index(side)]) * ticks_per_us /"),
    # The draw_sides=split counters and their part of the line (docs/draw-path-plan.md 24.3).
    "split-draws-not-counted": ("        ++GraphicsTotals().split_draws;\n", ""),
    "legacy-reason-always-first": ("++GraphicsTotals().legacy_under_split[static_cast<std::size_t>(reason)];", "++GraphicsTotals().legacy_under_split[static_cast<std::size_t>(reason) * 0];"),
    "payload-short-counts-long": ("        totals.payload_short += short_ranges;", "        totals.payload_short += long_ranges + 0 * short_ranges;"),
    "payload-ranges-dropped": ("        totals.payload_ranges += ranges;\n", "        (void)ranges;\n"),
    "payload-unwritten-dropped": ("        totals.payload_unwritten += unwritten;\n", "        (void)unwritten;\n"),
    "flag-conflicts-dropped": ("        GraphicsTotals().flag_conflicts += count;", "        (void)count;"),
    "split-counters-on-compute": ("        return window.path[static_cast<std::size_t>(Path::Graphics)];", "        return window.path[static_cast<std::size_t>(Path::Compute)];"),
    "split-rate-per-window": ("Fixed(Detail::PerSecond(p.split_draws, seconds), 0)", "Fixed(Detail::PerSecond(p.split_draws, 1.0), 0)"),
    "legacy-reason-names-reversed": ("std::string{kLegacyReasonNames[reason]}", "std::string{kLegacyReasonNames[LegacyReasonCount - 1 - reason]}"),
    "line-omits-split-part": ('FormatTopSites(g, seconds, 5) + "; " + FormatSplit(g, seconds);', "FormatTopSites(g, seconds, 5);"),
    "line-unwritten-prints-short": ("std::to_string(p.payload_unwritten)", "std::to_string(p.payload_short)"),
    "line-conflicts-prints-long": ("std::to_string(p.flag_conflicts)", "std::to_string(p.payload_long)"),
    "splittable-percent-of-itself": ("Fixed(Detail::Percent(g.splittable, g.draws), 1)", "Fixed(Detail::Percent(g.splittable, g.splittable), 1)"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/draw_sides.h", TEST, "[draw-sides]", MUTATIONS,
                                 OUT, "draw-sides mutants", sys.argv[1:]))
