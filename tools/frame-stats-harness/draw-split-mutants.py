# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 24.3 (PD-1a, the descriptor queue ranges and the dirty flag overlay of a split draw).

Mutates a COPY of src/video_core/draw_split.h (the copy precedes src/ on the include path; the source is never touched),
builds src/tests/video_core/draw_split.cpp against it and runs every [draw-split] case alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("DRAW_SPLIT_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "draw-split-mutants"))
HEADER = ROOT / "src/video_core/draw_split.h"
TEST = ROOT / "src/tests/video_core/draw_split.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The late sets of a parallel draw (draw-path-plan 26).
    "late-sets-before-overlays": ("    texture.ApplyTo(flags);\n    buffer.ApplyTo(flags);\n    late.ApplyTo(flags);",
                                  "    late.ApplyTo(flags);\n    texture.ApplyTo(flags);\n    buffer.ApplyTo(flags);"),
    "late-sets-dropped-at-join": ("    buffer.ApplyTo(flags);\n    late.ApplyTo(flags);", "    buffer.ApplyTo(flags);\n    (void)late;"),
    "tracker-sets-write-flags-in-parallel": ("        late->SetAll(mask);\n    } else {\n        flags |= mask;\n    }",
                                             "        late->SetAll(mask);\n    }\n    flags |= mask;"),
    "tracker-sets-not-noted-by-side": ("    if (DirtyOverlay* const overlay = current_overlay) [[unlikely]] {\n        overlay->NoteSets(mask);\n    }\n}",
                                       "}"),
    "tracker-set-not-noted-by-side": ("    if (DirtyOverlay* const overlay = current_overlay) [[unlikely]] {\n        overlay->NoteSet(index);\n    }\n}",
                                      "}"),
    "late-scope-not-restored": ("    ~LateSetsScope() {\n        current_late_sets = previous;", "    ~LateSetsScope() {\n        (void)previous;"),
    # The ranges.
    "texture-range-has-no-width": ("        offset += counts[stage].texture;\n    }\n    ranges.total = offset;",
                                   "        offset += 0;\n    }\n    ranges.total = offset;"),
    "buffer-range-has-texture-width": ("        offset += counts[stage].buffer;\n", "        offset += counts[stage].texture;\n"),
    "total-off-by-one": ("    ranges.total = offset;", "    ranges.total = offset + 1;"),
    "buffer-offset-zero": ("        range.buffer_offset = offset;\n", "        range.buffer_offset = 0;\n"),
    "tiles-ignores-total": ("    return next == ranges.total;", "    return true;"),
    "tiles-ignores-buffer-count": ("        if (range.buffer_offset != next || range.buffer_count != counts[stage].buffer) {",
                                   "        if (range.buffer_offset != next) {"),
    "tiles-ignores-texture-offset": ("        if (range.texture_offset != next || range.texture_count != counts[stage].texture) {",
                                     "        if (range.texture_count != counts[stage].texture) {"),
    "verdict-short-and-long-swapped": ("(written < expected ? RangeVerdict::Short : RangeVerdict::Long)",
                                       "(written < expected ? RangeVerdict::Long : RangeVerdict::Short)"),
    "verdict-equal-or-less-is-exact": ("return written == expected ? RangeVerdict::Exact :", "return written <= expected ? RangeVerdict::Exact :"),
    # The overlay.
    "clear-keeps-a-pending-set": ("            clear_[word] |= bit;\n            set_[word] &= ~bit;", "            clear_[word] |= bit;"),
    "read-ignores-pending-set": ("        if ((set_[word] & bit) != 0) {\n            return true;", "        if ((set_[word] & bit) != 0) {\n            return real;"),
    "read-ignores-pending-clear": ("        if ((clear_[word] & bit) != 0) {\n            return false;", "        if ((clear_[word] & bit) != 0) {\n            return real;"),
    "real-read-not-noted": ("        read_real_[word] |= bit;\n", ""),
    "write-not-noted": ("        written_[word] |= bit;\n", ""),
    "apply-clear-sets": ("flags[word * 64 + static_cast<std::size_t>(std::countr_zero(bits))] = false;",
                         "flags[word * 64 + static_cast<std::size_t>(std::countr_zero(bits))] = true;"),
    "apply-set-clears": ("flags[word * 64 + static_cast<std::size_t>(std::countr_zero(bits))] = true;",
                         "flags[word * 64 + static_cast<std::size_t>(std::countr_zero(bits))] = false;"),
    "apply-first-word-only": ("        for (std::size_t word = 0; word < kWords; ++word) {\n            for (std::uint64_t bits = clear_[word];",
                              "        for (std::size_t word = 0; word < 1; ++word) {\n            for (std::uint64_t bits = clear_[word];"),
    "reset-keeps-pending": ("        *this = DirtyOverlay{};", "        written_ = {};"),
    "empty-ignores-last-word": ("        for (std::size_t word = 0; word < kWords; ++word) {\n            if (written_[word] != 0) {",
                                "        for (std::size_t word = 0; word + 1 < kWords; ++word) {\n            if (written_[word] != 0) {"),
    "conflict-both-written-ignored": ("(a.Written()[word] & b.Written()[word]) | (a.ReadReal()[word] & b.Written()[word]) |\n                                  (b.ReadReal()[word] & a.Written()[word]);",
                                      "(a.ReadReal()[word] & b.Written()[word]) |\n                                  (b.ReadReal()[word] & a.Written()[word]);"),
    "conflict-a-read-ignored": ("(a.Written()[word] & b.Written()[word]) | (a.ReadReal()[word] & b.Written()[word]) |\n                                  (b.ReadReal()[word] & a.Written()[word]);",
                                "(a.Written()[word] & b.Written()[word]) |\n                                  (b.ReadReal()[word] & a.Written()[word]);"),
    "conflict-b-read-ignored": ("(a.Written()[word] & b.Written()[word]) | (a.ReadReal()[word] & b.Written()[word]) |\n                                  (b.ReadReal()[word] & a.Written()[word]);",
                                "(a.Written()[word] & b.Written()[word]) | (a.ReadReal()[word] & b.Written()[word]);"),
    "conflict-first-word-only": ("    for (std::size_t word = 0; word < DirtyOverlay::kWords; ++word) {\n        const std::uint64_t bad",
                                 "    for (std::size_t word = 0; word < 1; ++word) {\n        const std::uint64_t bad"),
    "notesets-ignored": ("                set_[index / 64] |= std::uint64_t{1} << (index % 64);\n                clear_[index / 64] &= ~(std::uint64_t{1} << (index % 64));",
                         "                (void)index;"),
    "notesets-counts-as-written": ("                set_[index / 64] |= std::uint64_t{1} << (index % 64);\n                clear_[index / 64] &=",
                                   "                set_[index / 64] |= std::uint64_t{1} << (index % 64);\n                written_[index / 64] |= std::uint64_t{1} << (index % 64);\n                clear_[index / 64] &="),
    "notesets-first-word-only": ("        for (std::size_t index = 0; index < kFlags; ++index) {\n            if (mask[index]) {", "        for (std::size_t index = 0; index < 64; ++index) {\n            if (mask[index]) {"),
    # The helpers the caches call.
    "write-with-overlay-also-direct": ("        overlay->Write(index, value);\n        return;\n    }", "        overlay->Write(index, value);\n    }"),
    "direct-write-not-probed": ("    DrawSides::SharedWrite(site);\n    flags[index] = value;", "    (void)site;\n    flags[index] = value;"),
    "read-ignores-overlay": ("        return overlay->Read(index, flags[index]);", "        return flags[index];"),
    "scope-end-leaves-overlay": ("        current_overlay = previous;\n", ""),
    "scope-end-clears-instead-of-restoring": ("        current_overlay = previous;\n", "        current_overlay = nullptr;\n"),
    "scope-exception-not-applied": ("        if (std::uncaught_exceptions() > exceptions) {", "        if (false) {"),
    "scope-always-applies": ("        if (std::uncaught_exceptions() > exceptions) {", "        if (true) {"),
    "scope-exception-keeps-overlay": ("            overlay.ApplyTo(flags);\n            overlay.Reset();", "            overlay.ApplyTo(flags);"),
    "current-overlay-not-set": ("        current_overlay = &overlay;\n    }\n    ~CurrentOverlay() {", "        (void)overlay;\n    }\n    ~CurrentOverlay() {"),
    "current-overlay-not-restored": ("        current_overlay = previous; // an exception included", "        current_overlay = nullptr;"),
    "overlay-not-thread-local": ("inline thread_local DirtyOverlay* current_overlay{nullptr};", "inline DirtyOverlay* current_overlay{nullptr};"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/draw_split.h", TEST, "[draw-split]", MUTATIONS,
                                 OUT, "draw-split mutants", sys.argv[1:]))
