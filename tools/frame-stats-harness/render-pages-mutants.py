# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 29.4 (PD-2 E4d): video_core/render_pages.h, the stream-write guard's page marks
and the read-ahead leftover. Mutates a COPY of the header and runs the [render-view] cases of
src/tests/video_core/render_view.cpp alone through tools/common/header_mutants.py; only an assertion kills."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("RENDER_PAGES_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "render-pages-mutants"))
HEADER = ROOT / "src/video_core/render_pages.h"
TEST = ROOT / "src/tests/video_core/render_view.cpp"

MUTATIONS = {
    "range-first-page-only": ("for (std::uint64_t page = first; page <= last && page < pages; ++page) {",
                              "for (std::uint64_t page = first; page <= last && page == first && page < pages; ++page) {"),
    "stamp-lowered": ("while (seen < value && !stamps[page]", "while (seen != value && !stamps[page]"),
    "written-after-inclusive": ("return stamps[page].load(std::memory_order_relaxed) > value; });",
                                "return stamps[page].load(std::memory_order_relaxed) >= value; });"),
    "read-ahead-outside-packet": ("if (playing_packet == 0 || !marks->WrittenAfter(address, size, playing_packet)) {",
                                  "if (!marks->WrittenAfter(address, size, playing_packet)) {"),
    "read-ahead-not-counted": ("    counters.read_ahead.fetch_add(1, std::memory_order_relaxed);\n", ""),
    "pool-not-marked": ("            pool_words[page / 64].fetch_or(std::uint64_t{1} << (page % 64), std::memory_order_relaxed);",
                        "            (void)page;"),
    "pool-as-image": ("            return ((pool_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;",
                      "            return ((image_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;"),
    "pools-ignore-generation": ("        if (generation == marked_generation) {", "        if (true || generation == marked_generation) {"),
    "pools-same-twice": ("            if (kept[i] == params) {\n                return;", "            if (false && kept[i] == params) {\n                return;"),
    "guard-stable-ignores-move": ("    return before == after && (before & 1) == 0;", "    return static_cast<void>(after), (before & 1) == 0;"),
    "guard-stable-accepts-in-progress": ("    return before == after && (before & 1) == 0;", "    return before == after;"),
    "registration-not-marked": ("    marks->MarkImage(address, size);\n", ""),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/render_pages.h", TEST, "[render-view]", MUTATIONS,
                                 OUT, "render-pages mutants", sys.argv[1:]))
