# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/speed-round.md V8.3 (the DeviceContiguousSize memo).

Mutates a COPY of src/video_core/contiguous_run_cache.h (the copy precedes src/ on the include path; the source is
never touched), builds src/tests/video_core/contiguous_run_cache.cpp against it and runs every [contiguous-run] case
alone through the shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills
a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("CONTIGUOUS_RUN_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "contiguous-run-mutants"))
HEADER = ROOT / "src/video_core/contiguous_run_cache.h"
TEST = ROOT / "src/tests/video_core/contiguous_run_cache.cpp"
TOUCH = "        return run.gpu_addr <= last && first <= run.gpu_addr + run.size;"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The design's four: no touch at the ends, no widening, keep during a change, drop everything.
    "touch-open-interval": (TOUCH, "        return run.gpu_addr < last && first < run.gpu_addr + run.size;"),
    "no-big-page-widening": ("        const std::uint64_t first = gpu_addr & ~mask;\n        const std::uint64_t end = gpu_addr + size;\n        const std::uint64_t last = (end + mask) & ~mask;",
                             "        const std::uint64_t first = gpu_addr;\n        const std::uint64_t end = gpu_addr + size;\n        const std::uint64_t last = end + 0 * mask;"),
    "keep-during-change": ("        if (changes_in_progress != 0 || ticket.epoch != epoch) {",
                           "        if (false && (changes_in_progress != 0 || ticket.epoch != epoch)) {"),
    "drop-every-run": ("            if (slot.valid && Touches(slot.run, gpu_addr, size, big_page_size)) {",
                       "            if (slot.valid && (Touches(slot.run, gpu_addr, size, big_page_size) || true)) {"),
    # The pieces of the ticket and of the change mark.
    "store-ignores-change-now": ("        if (changes_in_progress != 0 || ticket.epoch != epoch) {",
                                 "        if (ticket.epoch != epoch) {"),
    "store-ignores-epoch": ("        if (changes_in_progress != 0 || ticket.epoch != epoch) {",
                            "        if (changes_in_progress != 0 || ticket.epoch != ticket.epoch) {"),
    "end-keeps-epoch": ("        --changes_in_progress;\n        ++epoch;\n", "        --changes_in_progress;\n"),
    "end-keeps-change-mark": ("        --changes_in_progress;\n", ""),
    "change-mark-is-a-flag": ("        --changes_in_progress;\n", "        changes_in_progress = 0;\n"),
    "begin-keeps-runs": ("        ++changes_in_progress;\n        return DropTouched(gpu_addr, size, big_page_size);",
                         "        ++changes_in_progress;\n        (void)gpu_addr;\n        (void)size;\n        (void)big_page_size;\n        return 0;"),
    "find-ignores-validity": ("            if (!slot.valid || gpu_addr < run.gpu_addr", "            if (gpu_addr < run.gpu_addr"),
    "incomplete-run-answers": ("            if (run.complete) {\n                return {.hit = true, .size = remaining};",
                               "            if (true) {\n                return {.hit = true, .size = remaining};"),
    "eviction-not-said": ("        return evicted ? StoreResult::KeptEvictingValid : StoreResult::Kept;",
                          "        return evicted ? StoreResult::Kept : StoreResult::Kept;"),
    "empty-run-kept": ("        if (run.size == 0) {\n            return StoreResult::NotKeptEmpty;", "        if (false) {\n            return StoreResult::NotKeptEmpty;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/contiguous_run_cache.h", TEST, "[contiguous-run]", MUTATIONS,
                                 OUT, "contiguous-run mutants", sys.argv[1:]))
