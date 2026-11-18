# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of common/overlay_figures.h (Overlay-B1: one sample is one presented frame; FrameCapture) on the shared
executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2.

Usage: python3 mutants.py [mutation-name...]"""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("OVERLAY_FIGURES_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "overlay-figures-mutants"))
HEADER_REL = "common/overlay_figures.h"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "frame-seconds-not-in-seconds": ("return {frametime_ms, frametime_ms / 1000.0};", "return {frametime_ms, frametime_ms};"),
    "present-keeps-frames-while-disabled": ("        if (!Enabled()) [[likely]] {\n            return;\n        }\n", ""),
    "first-present-is-a-frame": ("        if (has_last) {\n            if (frames_ms.size()", "        {\n            if (frames_ms.size()"),
    "last-present-not-updated": ("        last_ms = now_ms;\n", ""),
    "off-keeps-frames": ("        frames_ms.clear();\n", ""),
    "off-keeps-last-present": ("        has_last = false;\n", ""),
    "take-keeps-frames": ("        out.swap(frames_ms);\n", "        out = frames_ms;\n"),
    "bound-removed": ("if (frames_ms.size() < MaxFrames) {", "if (true) {"),
    "dropped-not-counted": ("                ++dropped;\n", ""),
    "dropped-not-reset-by-take": ("        dropped = 0;\n        std::vector<double> out;", "        std::vector<double> out;"),
}

if __name__ == "__main__":
    argv = sys.argv[1:]
    unknown = set(argv) - set(MUTATIONS)
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / HEADER_REL, HEADER_REL, ROOT / "src/tests/common/overlay_figures.cpp",
                                 "[overlay]", MUTATIONS, OUT, "overlay figures mutants", argv, warnings=["-Wall", "-Wextra"]))
