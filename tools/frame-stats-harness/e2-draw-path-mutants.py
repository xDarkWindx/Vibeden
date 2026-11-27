# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/critical-path-study.md 10.31 (E2-1, policy e2_draw_path): the pure parts of the experiment.

Mutates a COPY of src/video_core/e2_draw_path.h (the copy precedes src/ on the include path; the source is never
touched), builds src/tests/video_core/e2_draw_path.cpp against it and runs every [e2-draw-path] case alone through the
shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant.

Not covered here (no cloud build): the rasterizer's wiring (FillStages, Fill, CaptureHandles, TryPostDraw) and
Maxwell3D::ProcessCBBind's note."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("E2_DRAW_PATH_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "e2-draw-path-mutants"))
HEADER = ROOT / "src/video_core/e2_draw_path.h"
TEST = ROOT / "src/tests/video_core/e2_draw_path.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The modes.
    "mode-state-not-compact": ("return mode == Mode::State || mode == Mode::SingleLock;", "return mode == Mode::SingleLock;"),
    "mode-state-single-lock": ("    return mode == Mode::SingleLock;\n}", "    return mode != Mode::Off;\n}"),
    "mode-name-swapped": ("        return \"e2-1-state\";", "        return \"e2-1\";"),
    # The cbuf dirty mask (critical-path-study.md 10.31, item (b) of the task).
    "mask-note-stage-zero": ("bits[stage] |= std::uint32_t{1} << slot;", "bits[0] |= std::uint32_t{1} << slot;"),
    "mask-outside-not-remembered": ("        } else {\n            outside = true;\n        }", "        }"),
    "mask-take-keeps-bits": ("                ++visits;\n            }\n        }\n        Clear();", "                ++visits;\n            }\n        }"),
    "mask-take-first-bit-only": ("                pending &= pending - 1;", "                pending = 0;"),
    "mask-take-skips-last-stage": ("for (std::size_t stage = 0; stage < Stages; ++stage) {\n            std::uint32_t pending",
                                   "for (std::size_t stage = 0; stage + 1 < Stages; ++stage) {\n            std::uint32_t pending"),
    "mask-clear-keeps-outside": ("        bits.fill(0);\n        outside = false;", "        bits.fill(0);"),
    "mask-empty-ignores-outside": ("        return !outside;", "        return true;"),
    "delta-sends-unchanged": ("if (info.address != last.address || info.size != last.size || info.enabled != last.enabled) {\n            changes[count++]",
                              "if (true) {\n            changes[count++]"),
    "delta-ignores-enabled": ("info.size != last.size || info.enabled != last.enabled) {\n            changes[count++]",
                              "info.size != last.size) {\n            changes[count++]"),
    "delta-sent-not-updated": ("            last = info;\n", ""),
    # The topology in a posted draw's packet (critical-path-study.md 10.31 item 1, item (a) of the task).
    "topology-not-carried": ("        update.draw_topology = bound.topology;\n", ""),
    "topology-not-applied": ("        view.topology = update.draw_topology;\n", ""),
    "topology-only-applies-stale-full": ("    if (update.draw_state_full) {\n        view = update.draw_state;",
                                         "    if (true) {\n        view = update.draw_state;"),
    "topology-only-still-full": ("    update.draw_state_full = !topology_only;", "    update.draw_state_full = true;"),
    "topology-full-never-copied": ("    } else {\n        update.draw_state = bound;\n    }", "    } else {\n        (void)bound;\n    }"),
    # The page pointer reader of CaptureHandles (item (c) of the task).
    "page-crossing-word-by-pointer": ("if ((address & mask) > PageSize - sizeof(std::uint32_t)) {", "if ((address & mask) > PageSize) {"),
    "page-pointer-kept-across-pages": ("        if (const std::uint64_t base = address & ~mask; base != page) {",
                                       "        if (const std::uint64_t base = address & ~mask; page == ~std::uint64_t{0}) {"),
    "page-offset-dropped": ("std::memcpy(&word, pointer + (address & mask), sizeof(word));", "std::memcpy(&word, pointer + (address & mask & ~std::uint64_t{0xf}), sizeof(word));"),
    "page-lookup-every-word": ("        if (const std::uint64_t base = address & ~mask; base != page) {",
                               "        if (const std::uint64_t base = address & ~mask; true) {"),
    "page-null-pointer-read": ("        if (pointer == nullptr) {\n            ++word_reads;\n            return memory.ReadWord(address);\n        }\n        std::uint32_t word;",
                               "        if (pointer == nullptr) {\n            ++word_reads;\n            return 0;\n        }\n        std::uint32_t word;"),
    "page-pointer-read-not-noted": ("        memory.NotePointerRead();\n", ""),
    "page-word-reads-uncounted": ("            ++word_reads;\n            return memory.ReadWord(address);\n        }\n        if (const",
                                  "            return memory.ReadWord(address);\n        }\n        if (const"),
    # The Render thread line part.
    "line-said-with-off": ("    if (mode == Mode::Off) {\n        return {};", "    if (false) {\n        return {};"),
    "line-active-without-render-thread": ("    if (!render_thread_on) {\n        return line", "    if (!render_thread_on && false) {\n        return line"),
    "line-take-keeps-relocks": ("        s.relocks = take(relocks);", "        s.relocks = relocks.load();"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/e2_draw_path.h", TEST, "[e2-draw-path]", MUTATIONS, OUT,
                                 "e2_draw_path mutants", sys.argv[1:]))
