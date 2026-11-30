# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 20.1 (video_core/quiet_pages.h).

Mutates a COPY of the header (the source is never touched), builds src/tests/video_core/quiet_pages.cpp against it and
runs every [quiet-pages] case alone through tools/common/header_mutants.py."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("QUIET_PAGES_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "quiet-pages-mutants"))
HEADER = ROOT / "src/video_core/quiet_pages.h"
TEST = ROOT / "src/tests/video_core/quiet_pages.cpp"

SET_BLOCK = """        std::uint64_t set = 0;
        for (const Range& range : ranges) {
            set += Mark(range.first, range.second);
        }
        between();
        if (epoch.load(std::memory_order_seq_cst) != e0) {
            for (const Range& range : ranges) {
                Unmark(range.first, range.second);
            }
            Add(conflicts, 1);
            return false;
        }
"""
COMPARE = """        if (epoch.load(std::memory_order_seq_cst) != e0) {
            for (const Range& range : ranges) {
                Unmark(range.first, range.second);
            }
            Add(conflicts, 1);
            return false;
        }
"""
MARK = """        std::uint64_t set = 0;
        for (const Range& range : ranges) {
            set += Mark(range.first, range.second);
        }
"""

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "set-after-compare": (SET_BLOCK, "        std::uint64_t set = 0;\n" + COMPARE + "        between();\n" +
                          MARK.split("\n", 1)[1]),
    "epoch-compare-removed": ("if (epoch.load(std::memory_order_seq_cst) != e0) {", "if (false && epoch.load(std::memory_order_seq_cst) != e0) {"),
    "epoch-compare-inverted": ("if (epoch.load(std::memory_order_seq_cst) != e0) {", "if (epoch.load(std::memory_order_seq_cst) == e0) {"),
    "conflict-keeps-last-range": ("            for (const Range& range : ranges) {\n                Unmark(range.first, range.second);\n            }\n            Add(conflicts, 1);",
                                  "            for (const Range& range : ranges.first(ranges.size() - 1)) {\n                Unmark(range.first, range.second);\n            }\n            Add(conflicts, 1);"),
    "arm-clear-before-epoch": ("        epoch.fetch_add(1, std::memory_order_seq_cst);\n        between();\n        Add(bits_cleared, Unmark(address, size));",
                               "        Add(bits_cleared, Unmark(address, size));\n        between();\n        epoch.fetch_add(1, std::memory_order_seq_cst);"),
    "arm-no-epoch": ("        epoch.fetch_add(1, std::memory_order_seq_cst);\n        between();", "        between();"),
    "arming-no-epoch": ("            if (!bumped) {\n                pages->epoch.fetch_add(1, std::memory_order_seq_cst);\n                bumped = true;\n            }\n", ""),
    "arming-bump-every-word": ("                bumped = true;\n", ""),
    "arming-clears-after-bump-skipped": ("            Add(pages->bits_cleared, pages->UnmarkWord(index, mask));", "            Add(pages->bits_cleared, pages->UnmarkWord(index, mask & ~std::uint64_t{1}));"),
    "any-instead-of-all-word": ("if ((words[static_cast<std::size_t>(page / 64)].load(std::memory_order_seq_cst) & mask) != mask) {\n                return false;",
                                "if ((words[static_cast<std::size_t>(page / 64)].load(std::memory_order_seq_cst) & mask) == 0) {\n                return false;"),
    "any-instead-of-all-batch": ("            if (!AllQuietNoFence(range.first, range.second)) {\n                return false;\n            }\n        }\n        return true;",
                                 "            if (AllQuietNoFence(range.first, range.second)) {\n                return true;\n            }\n        }\n        return false;"),
    "last-page-off-by-one-read": ("        const std::uint64_t last = end >> PageBits;\n        if (last >= Pages) {\n            return false;\n        }\n        std::uint64_t page = first;",
                                  "        const std::uint64_t last = (end >> PageBits) - 1;\n        if (last >= Pages) {\n            return false;\n        }\n        std::uint64_t page = first;"),
    "last-page-off-by-one-set": ("        const std::uint64_t last = end >> PageBits;\n        std::uint64_t set = 0;", "        const std::uint64_t last = (end - 1) >> PageBits;\n        std::uint64_t set = 0;"),
    "last-page-off-by-one-clear": ("(std::min)(end < address ? ~std::uint64_t{0} >> PageBits : end >> PageBits, Pages - 1)", "(std::min)(end < address ? ~std::uint64_t{0} >> PageBits : (end >> PageBits) - 1, Pages - 1)"),
    "empty-batch-true": ("        if (ranges.empty()) {\n            return false;\n        }\n        FullFence();", "        FullFence();"),
    "empty-range-true": ("    [[nodiscard]] bool AllQuietNoFence(std::uint64_t address, std::uint64_t size) const {\n        if (size == 0) {\n            return false;",
                         "    [[nodiscard]] bool AllQuietNoFence(std::uint64_t address, std::uint64_t size) const {\n        if (size == 0) {\n            return true;"),
    "cleared-count-all-mask": ("return static_cast<std::uint64_t>(std::popcount(before & mask));", "return static_cast<std::uint64_t>(std::popcount(before | mask));"),
    "set-count-conflict-counted": ("        Add(bits_set, set);\n        return true;", "        Add(bits_set, set);\n        Add(conflicts, 1);\n        return true;"),
    # docs/critical-path-study.md 10.126 (T1): the owner index. Each keeps every parameter in use (-Werror).
    "owner-arm-skips-owner": ("        owner->Arm(address, size);", "        general->Arm(address, size);"),
    "owner-arm-skips-general": ("        general->Arm(address, size);\n    }\n    if (owner", "        owner->Arm(address, size);\n    }\n    if (owner"),
    "owner-arm-other-owner": ("ArmOwnerPages(SessionQuietPages(), SessionOwnerQuietPages(owner), address, size);",
                              "ArmOwnerPages(SessionQuietPages(), SessionOwnerQuietPages(static_cast<QuietOwner>("
                              "(static_cast<std::size_t>(owner) + 1) % QuietOwnerCount)), address, size);"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/quiet_pages.h", TEST, "[quiet-pages]", MUTATIONS,
                                 OUT, "quiet-pages mutants", sys.argv[1:]))
