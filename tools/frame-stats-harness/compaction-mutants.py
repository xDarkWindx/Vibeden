# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/speed-round.md V7.2 item 3 (the compaction plan of the disk pipeline cache).

Mutates a COPY of src/video_core/pipeline_cache_compaction.h (the copy precedes src/ on the include path; the source is
never touched), builds src/tests/video_core/pipeline_cache_compaction.cpp against it and runs every
[pipeline-cache-compaction] case alone through the shared Catch2 executor via tools/common/header_mutants.py. Only a
normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("COMPACTION_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "compaction-mutants"))
HEADER = ROOT / "src/video_core/pipeline_cache_compaction.h"
TEST = ROOT / "src/tests/video_core/pipeline_cache_compaction.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "stopped-compacts": ("    if (stopped) {", "    if (false && stopped) {"),
    "partial-compacts": ("    if (!read_to_end) {", "    if (false && !read_to_end) {"),
    "pending-compacts": ("return r.outcome == Outcome::Pending;", "return r.outcome == Outcome::Pending && false;"),
    "gap-accepted": ("if (record.begin != at || record.end <= record.begin) {", "if (record.end < record.begin) {"),
    "empty-record-accepted": ("record.end <= record.begin", "record.end < record.begin"),
    "trailing-bytes-accepted": ("if (at != file_size || header_size > file_size) {", "if (header_size > file_size) {"),
    "failed-kept": ("        if (record.outcome == Outcome::Failed) {\n            ++plan.removed_failed;\n            continue;\n        }\n", ""),
    "stale-kept": ("        if (record.outcome == Outcome::Stale) {\n            ++plan.removed_stale;\n            continue;\n        }\n", ""),
    "device-dropped": ("    std::vector<Range> keep;\n    if (header_size != 0) {",
                       "    std::vector<Range> keep;\n    for (const Record& r : records) if (r.outcome == Outcome::Device) ++plan.removed_failed;\n    if (header_size != 0) {"),
    "first-of-group-stays": ("            last[record.group] = index;", "            last.try_emplace(record.group, index);"),
    "failed-can-win-group": ("if (record.outcome != Outcome::Failed && record.outcome != Outcome::Stale &&",
                             "if (record.outcome != Outcome::Stale &&"),
    "no-group-collides": ("record.outcome != Outcome::Stale && record.group != NoGroup) {",
                          "record.outcome != Outcome::Stale) {"),
    "header-dropped": ("    if (header_size != 0) {\n        keep.push_back({0, header_size});\n    }\n", ""),
    "no-merge": ("if (!keep.empty() && keep.back().end == record.begin) {", "if (false) {"),
    "size-after-whole": ("    plan.bytes_after = kept_bytes;\n", ""),
    "rewrite-with-nothing": ("    if (plan.removed == 0) {\n        return plan;\n    }\n", ""),
    "pending-replaces": ("    return earlier == Outcome::Failed;", "    return earlier == Outcome::Failed || earlier == Outcome::Pending;"),
    "nothing-replaces": ("    return earlier == Outcome::Failed;", "    return earlier == Outcome::Failed && earlier == Outcome::Built;"),
    "duplicates-not-counted": ("plan.removed = plan.removed_failed + plan.removed_stale + plan.removed_duplicates;",
                               "plan.removed = plan.removed_failed + plan.removed_stale;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/pipeline_cache_compaction.h", TEST,
                                 "[pipeline-cache-compaction]", MUTATIONS, OUT, "compaction mutants", sys.argv[1:]))
