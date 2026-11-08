# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for inventory 7.7.5/7.7.7 (B2).

Mutates a COPY of src/video_core/staging_invalidate.h (the copy precedes src/ on the include path; the source is
never touched), builds src/tests/video_core/staging_invalidate.cpp against it and runs every [invalidate] case alone
through the shared Catch2 executor (tools/common/catch2_executor.py, the one the L4 runner uses) via
tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("STAGING_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "staging-invalidate-mutants"))
HEADER = ROOT / "src/video_core/staging_invalidate.h"
TEST = ROOT / "src/tests/video_core/staging_invalidate.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The consumer goes back to looking at the pool (here: a probe the test fake counts).
    "search-pool": ("    case State::NonCoherent: {\n", "    case State::NonCoherent: {\n        api.ProbePool(descriptor.memory);\n"),
    "ignore-absolute-offset": ("    out.offset = facts.offset;\n", "    out.offset = 0;\n"),
    "no-clamp-to-object": ("    if (size > remaining) {", "    if (false && size > remaining) {"),
    "no-atom-rounding": ("    std::uint64_t size = (facts.size + atom - 1) / atom * atom;", "    std::uint64_t size = facts.size;"),
    "whole-block-size": ("    out.size = size;\n", "    out.size = facts.block_size;\n"),
    "absent-as-coherent": ("    case State::Absent:\n        break;\n", "    case State::Absent:\n        return;\n"),
    "ignore-vkresult": ("        if (result != 0) {", "        if (false && result != 0) {"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/staging_invalidate.h", TEST, "[invalidate]", MUTATIONS,
                                 OUT, "staging-invalidate mutants", sys.argv[1:]))
