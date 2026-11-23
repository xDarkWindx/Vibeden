# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for P-4 (video_core/macro_write_batch.h, policy macro_write_batch; docs/ocarina-walk-design.md 5).

Mutates a COPY of the header (the source is never touched), builds src/tests/video_core/macro_write_batch.cpp against it
and runs every [macro-write-batch] case alone through tools/common/header_mutants.py.

Usage: python3 tools/frame-stats-harness/macro-write-batch-mutants.py [mutation-name...]
Env:   MACRO_WRITE_BATCH_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/macro-write-batch-mutants)"""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("MACRO_WRITE_BATCH_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "macro-write-batch-mutants"))
HEADER = ROOT / "src/video_core/macro_write_batch.h"
TEST = ROOT / "src/tests/video_core/macro_write_batch.cpp"

# Each pattern must occur exactly once in the header.
# Not listed, equivalent mutant: reading the write position before Reserve(1) in Append (a one-word entry never skips to the
# ring's start, so the position does not move).
MUTATIONS = {
    # The codec.
    "pack-keeps-17-bits": ("return std::uint64_t{method & 0xffff} | (std::uint64_t{argument} << 32);",
                           "return std::uint64_t{method & 0x1ffff} | (std::uint64_t{argument} << 32);"),
    "pack-drops-argument-high": ("return std::uint64_t{method & 0xffff} | (std::uint64_t{argument} << 32);",
                                 "return std::uint64_t{method & 0xffff} | (std::uint64_t{argument & 0x7fffffff} << 32);"),
    "pair-method-wide": ("return static_cast<std::uint32_t>(pair & 0xffff);", "return static_cast<std::uint32_t>(pair & 0xffffff);"),
    "head-count-low": ("return kind | (std::uint64_t{count} << 32);", "return kind | (std::uint64_t{count} << 31);"),
    "run-words-single-as-block": ("return count == 1 ? 1 : std::uint64_t{1} + count;", "return std::uint64_t{1} + count;"),
    # The decision.
    "classify-ignores-adjacency": ("if (block.count == 0 || block.head + RunWords(block.count) != write_position) {",
                                   "if (block.count == 0) {"),
    "classify-ignores-none": ("if (block.count == 0 || block.head + RunWords(block.count) != write_position) {",
                              "if (block.head + RunWords(block.count) != write_position) {"),
    "classify-ignores-publish": ("if (block.head < published) {", "if (block.head < published && false) {"),
    "classify-publish-off-by-one": ("if (block.head < published) {", "if (block.head + 1 < published) {"),
    "classify-ignores-cap": ("    if (block.count >= MaxWrites) {\n        return Start::Full;\n    }\n", ""),
    "classify-cap-off-by-one": ("if (block.count >= MaxWrites) {", "if (block.count > MaxWrites) {"),
    "classify-join-needs-one": ("const std::uint64_t needed = block.count == 1 ? 2 : 1;", "const std::uint64_t needed = 1;"),
    "classify-ignores-wrap": ("if (index == 0 || index + needed > ring_words) {", "if (index + needed > ring_words) {"),
    "classify-ignores-crossing": ("if (index == 0 || index + needed > ring_words) {", "if (index == 0) {"),
    "classify-ignores-room": ("if (write_position + needed - consumed > ring_words) {", "if (write_position + needed - consumed > ring_words && false) {"),
    "classify-room-off-by-one": ("if (write_position + needed - consumed > ring_words) {",
                                 "if (write_position + needed - consumed > ring_words + 1) {"),
    "classify-no-join": ("return block.count == 1 ? Start::Join : Start::Extend;", "return Start::Extend;"),
    "classify-publish-after-cap": ("    if (block.head < published) {\n        return Start::AfterPublish;\n    }\n    if (block.count >= MaxWrites) {\n        return Start::Full;\n    }\n",
                                   "    if (block.count >= MaxWrites) {\n        return Start::Full;\n    }\n    if (block.head < published) {\n        return Start::AfterPublish;\n    }\n"),
    # Append.
    "extend-keeps-head": ("        ++block.count;\n        // The head last: every word is written before the Commit that may publish them.\n        ring.Word(block.head) = Head(kind, block.count);\n",
                          "        ++block.count;\n"),
    "extend-no-count": ("        ++block.count;\n        // The head last", "        // The head last"),
    "join-drops-first": ("ring.Word(ring.WritePosition()) = block.first;", "ring.Word(ring.WritePosition()) = pair;"),
    "join-keeps-single": ("        ring.Word(block.head) = Head(kind, 2);\n", ""),
    "join-commits-one": ("        ring.Word(block.head) = Head(kind, 2);\n        ring.Commit(2);", "        ring.Word(block.head) = Head(kind, 2);\n        ring.Commit(1);"),
    "start-no-first": ("    block.first = pair;\n", ""),
    "start-as-block": ("    entry[0] = single;\n", "    entry[0] = Head(kind, 1) | (single & 0);\n"),
    # The back's walk.
    "walk-skips-last": ("for (std::uint32_t i = 0; i < count; ++i) {\n        apply(", "for (std::uint32_t i = 0; i + 1 < count; ++i) {\n        apply("),
    "walk-size-short": ("return std::size_t{1} + count;", "return std::size_t{0} + count;"),
    # verify's expectation.
    "expected-filter-as-passthrough": ("    case Shadow::TrackWithFilter:\n        return {argument, argument};",
                                       "        return {argument, argument};\n    case Shadow::TrackWithFilter:"),
    "expected-replay-takes-argument": ("return {shadow_before, shadow_before};", "return {argument, shadow_before};"),
    "expected-passthrough-tracks": ("return {argument, shadow_before};\n}", "return {argument, argument};\n}"),
    "same-ignores-dirty": ("return expected.reg == reg && expected.shadow == shadow && dirty;",
                           "return expected.reg == reg && expected.shadow == shadow && (dirty || !dirty);"),
    "same-ignores-shadow": ("return expected.reg == reg && expected.shadow == shadow && dirty;",
                            "return static_cast<void>(shadow), expected.reg == reg && dirty;"),
    # The counters and the line.
    "verify-mismatch-ignored": ("    if (!same) {\n        Detail::Add(counters.verify_mismatches, 1);", "    if (same) {\n        Detail::Add(counters.verify_mismatches, 1);"),
    "take-keeps-left-out": ("totals.left_out = Detail::Take(counters.left_out);", "totals.left_out = counters.left_out.load();"),
    "take-keeps-starts": ("totals.starts[i] = Detail::Take(counters.starts[i]);", "totals.starts[i] = counters.starts[i].load();"),
    "block-writes-one-per-join": ("return 2 * Blocks(t) + t.starts[static_cast<std::size_t>(Start::Extend)];",
                                  "return Blocks(t) + t.starts[static_cast<std::size_t>(Start::Extend)];"),
    "runs-count-joins": ("if (i != static_cast<std::size_t>(Start::Extend) && i != static_cast<std::size_t>(Start::Join)) {",
                         "if (i != static_cast<std::size_t>(Start::Extend)) {"),
    "format-off-ignored": ("    if (t.mode == Mode::Off) {\n        return line + \"off\";\n    }\n", ""),
    "format-verify-always": ("    if (t.mode == Mode::Verify) {\n        line += \"; verify: \"", "    if (t.mode != Mode::Off) {\n        line += \"; verify: \""),
    "format-rate-of-window": ("return Fixed(Detail::PerSecond(value, seconds), 0) + \"/s\";",
                              "return Fixed(Detail::PerSecond(value, seconds * 2.0), 0) + \"/s\";"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/macro_write_batch.h", TEST, "[macro-write-batch]", MUTATIONS,
                                 OUT, "macro-write-batch mutants", sys.argv[1:]))
