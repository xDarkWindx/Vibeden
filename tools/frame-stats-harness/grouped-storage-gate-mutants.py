# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 32.207 (policy grouped_storage): the pure gate of
src/video_core/buffer_cache/grouped_storage_gate.h. Mutates a COPY of the header, builds
src/tests/video_core/grouped_storage_gate.cpp against it and runs every [grouped-storage] case alone through the shared
Catch2 executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("GROUPED_STORAGE_GATE_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "grouped-storage-gate-mutants"))
HEADER = ROOT / "src/video_core/buffer_cache/grouped_storage_gate.h"
TEST = ROOT / "src/tests/video_core/grouped_storage_gate.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "null-by-gpu-only": ("    return range.gpu_addr == 0 || range.size == 0;", "    return range.gpu_addr == 0;"),
    "null-by-size-only": ("    return range.gpu_addr == 0 || range.size == 0;", "    return range.size == 0;"),
    "odd-null-ignored": ("            if (range.device_addr != 0) {\n                return Verdict::OddNull;",
                         "            if (false) {\n                return Verdict::OddNull;"),
    "device-zero-ignored": ("        if (range.device_addr == 0) {\n            return Verdict::OddNull;",
                            "        if (false) {\n            return Verdict::OddNull;"),
    "gpu-overflow-ignored": ("        if (range.gpu_addr > std::numeric_limits<std::uint64_t>::max() - range.size ||",
                             "        if (false ||"),
    "gpu-overflow-off-by-one": ("        if (range.gpu_addr > std::numeric_limits<std::uint64_t>::max() - range.size ||",
                                "        if (range.gpu_addr >= std::numeric_limits<std::uint64_t>::max() - range.size ||"),
    "device-overflow-ignored": ("            range.device_addr > std::numeric_limits<std::uint64_t>::max() - range.size) {",
                                "            false) {"),
    "contiguity-ignored": ("        if (!range.contiguous) {", "        if (false) {"),
    "too-many-ignored": ("    if (checked > MaxChecked) {", "    if (false) {"),
    "too-many-off-by-one": ("    if (checked > MaxChecked) {", "    if (checked >= MaxChecked) {"),
    "pairs-null-a-checked": ("        if (IsNull(a)) {\n            continue;\n        }\n        for",
                             "        for"),
    "same-range-ignores-size": ("            if (a.gpu_addr == b.gpu_addr && a.size == b.size && a.device_addr == b.device_addr) {",
                                "            if (a.gpu_addr == b.gpu_addr && a.device_addr == b.device_addr) {"),
    "same-range-ignores-device": ("            if (a.gpu_addr == b.gpu_addr && a.size == b.size && a.device_addr == b.device_addr) {",
                                  "            if (a.gpu_addr == b.gpu_addr && a.size == b.size) {"),
    "gpu-overlap-ignored": ("            if (Overlap(a.gpu_addr, a.size, b.gpu_addr, b.size)) {", "            if (false) {"),
    "device-alias-ignored": ("            if (Overlap(a.device_addr, a.size, b.device_addr, b.size)) {", "            if (false) {"),
    "overlap-touching": ("    return a < b + b_size && b < a + a_size;", "    return a <= b + b_size && b <= a + a_size;"),
    "overlap-one-side": ("    return a < b + b_size && b < a + a_size;", "    return a < b + b_size && ((void)a_size, true);"),
    "pairs-skip-next": ("        for (std::size_t j = i + 1; j < ranges.size(); ++j) {",
                        "        for (std::size_t j = i + 2; j < ranges.size(); ++j) {"),
    "memo-key-ignored": ("        if (slot >= N || !valid[slot] || keys[slot] != key) {", "        if (slot >= N || !valid[slot] || ((void)key, false)) {"),
    "memo-valid-ignored": ("        if (slot >= N || !valid[slot] || keys[slot] != key) {", "        if (slot >= N || keys[slot] != key) {"),
    "memo-answer-true": ("        answers[slot] = contiguous;", "        answers[slot] = ((void)contiguous, true);"),
    "note-skip-as-draw": ("        Add(compute ? c.skipped_dispatches : c.skipped_draws);", "        Add(((void)compute, c.skipped_draws));"),
    "note-no-verdict": ("    Add(c.verdicts[static_cast<std::size_t>(verdict)]);", "    (void)verdict;"),
    "take-keeps": ("    t.skipped_draws = take(c.skipped_draws);", "    t.skipped_draws = c.skipped_draws.load();"),
    "line-walks-as-hits": ("<< \"/s, walked \" << rate(t.contiguity_walks)", "<< \"/s, walked \" << rate(t.contiguity_hits)"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/buffer_cache/grouped_storage_gate.h", TEST,
                                 "[grouped-storage]", MUTATIONS, OUT, "grouped-storage-gate mutants", sys.argv[1:]))
