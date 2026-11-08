# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Apply one named mutation to a copy of video_core/staging_invalidate.h; each must match exactly once."""
import sys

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

name, source, target = sys.argv[1:4]
old, new = MUTATIONS[name]
text = open(source, newline="").read()
if text.count(old) != 1:
    sys.exit(f"mutation {name}: pattern found {text.count(old)} times")
open(target, "w", newline="").write(text.replace(old, new))
