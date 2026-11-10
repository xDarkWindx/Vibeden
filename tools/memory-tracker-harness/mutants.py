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
    # E1-A (docs/gpu-contract-inventory.md, 7.9.11), the hint of a manager with nothing dirty. "Exit without looking at
    # clear" is not here: it is an equivalent mutant (with no CPU bit there is no range to emit).
    "hint-not-raised-cpu": ("if (enable && type == Type::CPU) {", "if (false) {"),
    "hint-not-raised-cached": ("if (enable && type == Type::CachedCPU) {", "if (false) {"),
    "hint-not-raised-flush": ("        cpu_hint = true; // the cached bits move", "        // the cached bits move"),
    "hint-lowered-without-untracked": ("                any |= untracked_words[index];", ""),
    "hint-lowered-on-queried-words": (
        "for (size_t index = 0; index < num_words; ++index) {",
        "for (size_t index = (std::min)(GetWordPage(offset).first, num_words); "
        "index < (std::min)(GetWordPage(offset + size_t(size) + BYTES_PER_WORD - 1).first, num_words); ++index) {"),
    "exit-ignores-type": ("if (clear && type == Type::CPU && !cpu_hint) {", "if (clear && !cpu_hint) {"),
}

if __name__ == "__main__":
    GEN.mkdir(parents=True, exist_ok=True)
    test = GEN / "tracker_cases.cpp"
    extract.build(test)
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / HEADER_REL, HEADER_REL, test, "*", MUTATIONS, OUT,
                                 "memory-tracker mutants", sys.argv[1:], warnings=["-Wall"],
                                 extra_includes=[HERE / "stub"]))
