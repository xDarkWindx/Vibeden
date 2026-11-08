# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the MemoryTracker cases against word_manager.h on the shared executor
(tools/common/header_mutants.py): only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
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
OUT = Path(os.environ.get("MEMORY_TRACKER_MUTANTS_OUT", TMP / "memory-tracker-mutants"))
GEN = Path(os.environ.get("MEMORY_TRACKER_MUTANTS_GEN", TMP / "memory-tracker-mutants-gen"))
HEADER_REL = "video_core/buffer_cache/word_manager.h"

# Each pattern must occur exactly once in the header. A wrong sign is not here: it makes the fake rasterizer throw
# "negative page" out of a noexcept function (std::terminate), which the executor rightly refuses as not an assertion.
MUTATIONS = {
    # Contiguous ranges are no longer merged before the batch call.
    "no-coalesce": ("if (cur_addr + cur_size == ranges[i].first) {", "if (false) {"),
    # The collected ranges never reach the tracker.
    "drop-batch": ("        tracker->UpdatePagesCachedBatch(coalesced, delta);", "        (void)coalesced;"),
}

if __name__ == "__main__":
    GEN.mkdir(parents=True, exist_ok=True)
    test = GEN / "tracker_cases.cpp"
    extract.build(test)
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / HEADER_REL, HEADER_REL, test, "*", MUTATIONS, OUT,
                                 "memory-tracker mutants", sys.argv[1:], warnings=["-Wall"],
                                 extra_includes=[HERE / "stub"]))
