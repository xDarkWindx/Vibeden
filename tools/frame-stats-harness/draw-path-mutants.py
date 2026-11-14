# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/speed-round.md V10.3 (the measure before the design of a persistent draw).

Mutates a COPY of src/video_core/draw_path_stats.h (the copy precedes src/ on the include path; the source is never
touched), builds src/tests/video_core/draw_path_stats.cpp against it and runs every [draw-path-stats] case alone through
the shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant;
anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("DRAW_PATH_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "draw-path-mutants"))
HEADER = ROOT / "src/video_core/draw_path_stats.h"
TEST = ROOT / "src/tests/video_core/draw_path_stats.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # Item 1: draw coherence.
    "coherence-first-use-compared": ("        if (kept.pipeline == nullptr) {\n            ++counters.first_use;",
                                     "        if (false) {\n            ++counters.first_use;"),
    "coherence-use-not-kept": ("        kept = now;\n", ""),
    "coherence-consecutive-by-kept": ("const bool consecutive = now.pipeline != nullptr && now.pipeline == last_pipeline;",
                                      "const bool consecutive = now.pipeline != nullptr && now.pipeline == kept.pipeline;"),
    "coherence-last-pipeline-not-moved": ("        last_pipeline = now.pipeline;\n", ""),
    "coherence-field-skipped": ("for (std::size_t field = 0; field < FieldCount; ++field) {\n                if (kept.fields",
                                "for (std::size_t field = 1; field < FieldCount; ++field) {\n                if (kept.fields"),
    "coherence-epoch-ignored": ("                    epoch_moved = true;\n", ""),
    "coherence-take-forgets-pipeline": ("        return std::exchange(counters, CoherenceCounters{});",
                                        "        last_pipeline = nullptr;\n        return std::exchange(counters, CoherenceCounters{});"),
    "coherence-percent-of-draws": ("    const std::uint64_t compared = c.draws - c.first_use;\n    const auto same",
                                   "    const std::uint64_t compared = c.draws;\n    const auto same"),
    # DP0: the simulation of the ways to keep a draw.
    "sim-first-use-compared": ("        const bool compared = kept.started;", "        const bool compared = true;"),
    "sim-shift-stops-early": ("        for (std::size_t i = from; i > 0; --i) {", "        for (std::size_t i = from; i > 1; --i) {"),
    "sim-evicts-wrong-entry": ("from = size < RecentCount ? size++ : RecentCount - 1;", "from = size < RecentCount ? size++ : RecentCount - 2;"),
    "sim-bucket-boundary": ("return index < 4 ? Position::UpToFour : Position::UpToEight;",
                            "return index < 3 ? Position::UpToFour : Position::UpToEight;"),
    "sim-age-previous-open": ("return frame == last_use_frame + 1 ? Age::PreviousFrame : Age::Older;",
                              "return frame > last_use_frame ? Age::PreviousFrame : Age::Older;"),
    "sim-five-together-is-first": ("hashes[static_cast<std::size_t>(SimField::All)] = CombineHashes(inputs);",
                                   "hashes[static_cast<std::size_t>(SimField::All)] = inputs[0];"),
    "sim-miss-counted-as-hit": ("++counters.position[field][static_cast<std::size_t>(Position::Outside)];",
                                "++counters.position[field][static_cast<std::size_t>(Position::UpToEight)];"),
    "sim-reset-keeps": ("    void Reset() {\n        counters = {};\n    }\n\nprivate:\n    SimulationCounters counters{};",
                        "    void Reset() {\n    }\n\nprivate:\n    SimulationCounters counters{};"),
    "sim-line-not-cumulative": ("            cumulative += c.position[field][position];", "            cumulative = c.position[field][position];"),
    "sim-line-percent-of-draws": ("    const std::uint64_t compared = c.draws - c.first_use;\n    std::string line = \"Draw storage",
                                  "    const std::uint64_t compared = c.draws;\n    std::string line = \"Draw storage"),
    # DP0 addition: the same counts for the draws with a compact table (handle words, view and sampler ids).
    "sim-table-counts-all-draws": ("            if (has_table && field < TableFieldCount) {", "            if (field < TableFieldCount) {"),
    "sim-table-draws-all": ("        if (has_table) {\n            ++counters.table_draws;", "        if (true) {\n            ++counters.table_draws;"),
    "sim-table-first-use-uncounted": ("counters.table_first_use += compared ? 0 : 1;", "counters.table_first_use += 0;"),
    "sim-table-age-wrong-field": ("++counters.table_age[field][static_cast<std::size_t>(AgeOf(last_frame, frame))];",
                                  "++counters.table_age[0][static_cast<std::size_t>(AgeOf(last_frame, frame))];"),
    "sim-table-age-bucket": ("++counters.table_age[field][static_cast<std::size_t>(AgeOf(last_frame, frame))];",
                             "++counters.table_age[field][static_cast<std::size_t>(AgeOf(last_frame, frame + 1))];"),
    "sim-table-position-bucket": ("++counters.table_position[field][static_cast<std::size_t>(PositionOfIndex(index))];",
                                  "++counters.table_position[field][static_cast<std::size_t>(PositionOfIndex(index + 1))];"),
    "sim-table-miss-counted-as-hit": ("++counters.table_position[field][static_cast<std::size_t>(Position::Outside)];",
                                      "++counters.table_position[field][static_cast<std::size_t>(Position::UpToEight)];"),
    "sim-table-line-percent-of-draws": ("    const std::uint64_t table_compared = c.table_draws - c.table_first_use;",
                                        "    const std::uint64_t table_compared = c.table_draws;"),
    "sim-table-line-not-cumulative": ("            cumulative += c.table_position[field][position];", "            cumulative = c.table_position[field][position];"),
    "sim-table-line-rate-of-all-draws": ("Fixed(Detail::PerSecond(c.table_draws, seconds), 0)", "Fixed(Detail::PerSecond(c.draws, seconds), 0)"),
    # Item 2: uniform misses and copies.
    "miss-generation-after-address": ("    if (stored->generation != now.generation) {\n        return UniformMiss::Generation;\n    }\n",
                                      ""),
    "miss-address-space-ignored": ("stored->channel != now.channel || stored->address_space != now.address_space",
                                   "stored->channel != now.channel"),
    "miss-size-is-binding": ("        return UniformMiss::Size;", "        return UniformMiss::BindingChanged;"),
    "miss-take-keeps": ("        totals.misses[reason] = Detail::Take(counters.misses[reason]);",
                        "        totals.misses[reason] = counters.misses[reason].load();"),
    "uniform-root-as-fast": ("per_draw(t.root_calls, 2) + \" copies of \"", "per_draw(t.fast_calls, 2) + \" copies of \""),
    # Item 3: compact table split.
    "split-backwards-counted": ("            if (after[span] < before[span]) {\n                ++unmeasured;\n                return;",
                                "            if (false) {\n                ++unmeasured;\n                return;"),
    "split-rows-swapped": ("        const std::size_t row = with_table ? 1 : 0;", "        const std::size_t row = with_table ? 0 : 1;"),
    # Item 4: flush batches.
    "batch-inline-alone-is-mixed": ("        return one || words ? BatchOrigin::Mixed : BatchOrigin::Inline;",
                                    "        return BatchOrigin::Mixed;"),
    "batch-both-is-one-word": ("    if (one && words) {\n        return BatchOrigin::CbufBoth;\n    }\n", ""),
    "cbuf-origin-boundary": ("    return bytes <= 4 ? OriginCbufOneWord : OriginCbufWords;",
                             "    return bytes < 4 ? OriginCbufOneWord : OriginCbufWords;"),
    "batch-neither-always": ("    if (!texture_changed && !buffer_touched) {", "    if (!texture_changed || !buffer_touched) {"),
    "flush-take-keeps": ("    totals.batches = Detail::Take(counters.batches);", "    totals.batches = counters.batches.load();"),
    # Item 5: macro runs.
    "run-repeat-breaks": ("        } else if (outcome == WriteOutcome::ExecutableSent) {",
                          "        } else if (outcome != WriteOutcome::NotExecutableSent) {"),
    "run-not-ended-by-executable": ("        } else if (outcome == WriteOutcome::ExecutableSent) {\n            EndRun();",
                                    "        } else if (outcome == WriteOutcome::ExecutableSent) {\n            (void)0;"),
    "run-not-ended-by-macro": ("    void EndMacro() {\n        EndRun();", "    void EndMacro() {"),
    "run-bucket-off-by-one": ("length >= (std::uint64_t{2} << bucket)", "length > (std::uint64_t{2} << bucket)"),
    "run-longest-is-last": ("        totals.longest_run = (std::max)(totals.longest_run, current);",
                            "        totals.longest_run = current;"),
    "publish-longest-added": ("    Detail::Max(counters.longest_run, t.longest_run);", "    Detail::Add(counters.longest_run, t.longest_run);"),
    "publish-keeps-local": ("    const MacroTotals t = runs.Take();", "    const MacroTotals t = runs.Totals();"),
    # Items 5 and 6: engine registry, ring and method costs.
    "registry-class-not-updated": ("            if (seen == address) {\n                classes[slot].store",
                                   "            if (seen == address && false) {\n                classes[slot].store"),
    "registry-never-full": ("        full.store(true, std::memory_order_relaxed);", ""),
    "registry-reset-keeps-engines": ("            engines[slot].store(0, std::memory_order_relaxed);\n", ""),
    "costs-gross-time": ("        const std::uint64_t net = ticks > triggered ? ticks - triggered : 0;",
                         "        const std::uint64_t net = ticks;"),
    "costs-triggering-uncounted": ("        if (triggered != 0) {\n            ++entries_triggering;", "        if (false) {\n            ++entries_triggering;"),
    "costs-top-by-count": ("            if (row.count == 0 || row.net_ticks <= top.back().net_ticks) {",
                           "            if (row.count == 0 || row.count <= top.back().count) {"),
    "costs-outside-kept": ("        if (method >= Methods) {\n            ++outside;\n            return;",
                           "        if (method >= Methods) {\n            ++outside;\n            method &= Methods - 1;"),
    "ring-ticks-not-added": ("        ticks[row] += entry_ticks;", "        ticks[row] += 0 * entry_ticks;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/draw_path_stats.h", TEST, "[draw-path-stats]", MUTATIONS,
                                 OUT, "draw-path mutants", sys.argv[1:]))
