# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 13 (GW, video_core/gpu_wait_origins.h).

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/video_core/gpu_wait_origins.cpp against it and runs every [gpu-wait-origins] case alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("GPU_WAIT_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "gpu-wait-mutants"))
HEADER = ROOT / "src/video_core/gpu_wait_origins.h"
TEST = ROOT / "src/tests/video_core/gpu_wait_origins.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The origin bucket.
    "origin-always-other": ("        scheduler[static_cast<std::size_t>(origin)].Add(waited);", "        scheduler[0 * static_cast<std::size_t>(origin)].Add(waited);"),
    "origin-fence-is-present": ("        scheduler[static_cast<std::size_t>(origin)].Add(waited);",
                                "        scheduler[static_cast<std::size_t>(origin == Origin::Fence ? Origin::Present : origin)].Add(waited);"),
    "sync-callers-swapped": ("[static_cast<std::size_t>(caller)].Add(waited);", "[SyncCallerCount - 1 - static_cast<std::size_t>(caller)].Add(waited);"),
    "sync-core-not-clamped": ("sync[(std::min)(core, Cores)]", "sync[core % (Cores + 1)]"),
    "sync-other-threads-are-the-last-core": ("sync[(std::min)(core, Cores)]", "sync[(std::min)(core, Cores - 1)]"),
    # The cells.
    "cell-count-not-added": ("        count.fetch_add(1, std::memory_order_relaxed);", "        count.fetch_add(0, std::memory_order_relaxed);"),
    "cell-ticks-overwritten": ("        ticks.fetch_add(waited, std::memory_order_relaxed);", "        ticks.store(waited, std::memory_order_relaxed);"),
    "take-scheduler-keeps": ("        totals.scheduler[origin] = TakeCell(counters.scheduler[origin]);",
                             "        totals.scheduler[origin] = {counters.scheduler[origin].count.load(), counters.scheduler[origin].ticks.load()};"),
    "take-sync-keeps": ("            totals.sync[core][caller] = TakeCell(counters.sync[core][caller]);",
                        "            totals.sync[core][caller] = {counters.sync[core][caller].count.load(), counters.sync[core][caller].ticks.load()};"),
    # The line.
    "line-count-not-per-second": ("Detail::PerSecond(c.count, seconds)", "Detail::PerSecond(c.count, 1.0)"),
    "line-ticks-not-per-second": ("Detail::PerSecond(c.ticks, seconds) / ticks_per_us", "Detail::PerSecond(c.ticks, 1.0) / ticks_per_us"),
    "line-ticks-not-in-microseconds": ("Detail::PerSecond(c.ticks, seconds) / ticks_per_us", "Detail::PerSecond(c.ticks, seconds)"),
    "line-origins-in-enum-order": ("static constexpr std::array<Origin, OriginCount> order{Origin::Fence, Origin::Present, Origin::BufferCache,\n                                                           Origin::Other};",
                                   "static constexpr std::array<Origin, OriginCount> order{Origin::Other, Origin::Fence, Origin::Present,\n                                                           Origin::BufferCache};"),
    "line-callers-swapped": ("cell(t.sync[core][static_cast<std::size_t>(SyncCaller::Read)]) + \" | \" +\n                cell(t.sync[core][static_cast<std::size_t>(SyncCaller::Other)])",
                             "cell(t.sync[core][static_cast<std::size_t>(SyncCaller::Other)]) + \" | \" +\n                cell(t.sync[core][static_cast<std::size_t>(SyncCaller::Read)])"),
    "line-other-threads-row-is-a-core": ("(core < Cores ? \"core \" + std::to_string(core) : \"other threads\")", "(core <= Cores ? \"core \" + std::to_string(core) : \"other threads\")"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/gpu_wait_origins.h", TEST, "[gpu-wait-origins]", MUTATIONS,
                                 OUT, "gpu-wait mutants", sys.argv[1:]))
