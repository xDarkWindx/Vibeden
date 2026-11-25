# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 32.207 (policy uniform_page_memo): the pure memo of
src/video_core/buffer_cache/uniform_page_memo.h. Mutates a COPY of the header, builds
src/tests/video_core/uniform_page_memo.cpp against it and runs every [uniform-page-memo] case alone through the shared
Catch2 executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("UNIFORM_PAGE_MEMO_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "uniform-page-memo-mutants"))
HEADER = ROOT / "src/video_core/buffer_cache/uniform_page_memo.h"
TEST = ROOT / "src/tests/video_core/uniform_page_memo.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "page-not-shifted": ("    return {.address_space = address_space, .generation = generation, .page = gpu_addr >> grain_bits};",
                         "    return {.address_space = address_space, .generation = generation, .page = gpu_addr >> (grain_bits + 1)};"),
    "offset-mask-wide": ("    return gpu_addr & ((std::uint64_t{1} << grain_bits) - 1);",
                         "    return gpu_addr & ((std::uint64_t{1} << (grain_bits + 1)) - 1);"),
    "translate-key-ignored": ("        if (!translation_valid || key != now) {", "        if (!translation_valid || ((void)now, false)) {"),
    "translate-valid-ignored": ("        if (!translation_valid || key != now) {", "        if (key != now) {"),
    "translate-no-offset": ("        return device_page + PageOffset(gpu_addr, grain_bits);",
                            "        return device_page + ((void)gpu_addr, (void)grain_bits, 0);"),
    "keep-accepts-in-progress": ("        if (!MapGeneration::Stable(walked.generation) || after != walked.generation) {",
                                 "        if (after != walked.generation) {"),
    "keep-ignores-move": ("        if (!MapGeneration::Stable(walked.generation) || after != walked.generation) {",
                          "        if (!MapGeneration::Stable(walked.generation) || ((void)after, false)) {"),
    "keep-unstable-keeps-old": ("            translation_valid = false;\n            return false;", "            return false;"),
    "keep-base-not-page": ("        device_page = device_addr - PageOffset(gpu_addr, grain_bits);",
                           "        device_page = device_addr - ((void)gpu_addr, (void)grain_bits, 0);"),
    "decide-no-record-ignored": ("        if (!record_valid || !has_buffer) {", "        if (!has_buffer) {"),
    "decide-has-buffer-ignored": ("        if (!record_valid || !has_buffer) {", "        if (!record_valid || ((void)has_buffer, false)) {"),
    "decide-channel-ignored": ("        if (channel != channel_now) {", "        if (((void)channel_now, false)) {"),
    "decide-epoch-ignored": ("        if (epoch != epoch_now) {", "        if (((void)epoch_now, false)) {"),
    "decide-buffer-ignored": ("        if (held_index != buffer_index) {", "        if (((void)held_index, false)) {"),
    "decide-bounds-ignored": ("        return bounds() ? Reuse::Kept : Reuse::OutOfBounds;", "        return ((void)bounds, Reuse::Kept);"),
    "record-keeps-old-epoch": ("        epoch = epoch_now;", "        (void)epoch_now;"),
    "take-keeps": ("    t.translations_kept = take(c.translations_kept);",
                   "    t.translations_kept = c.translations_kept.load();"),
    "line-walked-as-kept": ("<< \"/s, walked \" << rate(t.translations_walked)", "<< \"/s, walked \" << rate(t.translations_kept)"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/buffer_cache/uniform_page_memo.h", TEST,
                                 "[uniform-page-memo]", MUTATIONS, OUT, "uniform-page-memo mutants", sys.argv[1:]))
