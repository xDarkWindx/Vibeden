# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 18.2 item 1 (renderer_vulkan/pipeline_key_registers.h).

Mutates a COPY of the header, builds src/tests/video_core/pipeline_key_registers.cpp against it and runs every case alone
through tools/common/header_mutants.py. Needs the fmt 10 headers that run.sh fetched."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

TMP = Path(os.environ.get("TMPDIR", "/tmp"))
OUT = Path(os.environ.get("PIPELINE_KEY_MUTANTS_OUT", TMP / "pipeline-key-mutants"))
FMT = Path(os.environ.get("PIPELINE_KEY_OUT", TMP / "pipeline-key-harness")) / "fmtinc"
HEADER = ROOT / "src/video_core/renderer_vulkan/pipeline_key_registers.h"
TEST = ROOT / "src/tests/video_core/pipeline_key_registers.cpp"
REL = "video_core/renderer_vulkan/pipeline_key_registers.h"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "drops-rt": ("    PIPELINE_KEY_REGISTER(rt),\n", ""),
    "drops-rasterize-enable": ("    PIPELINE_KEY_REGISTER(rasterize_enable),\n", ""),
    "drops-vertex-streams": ("    PIPELINE_KEY_REGISTER(vertex_streams),\n", ""),
    "drops-viewport-transform": ("    PIPELINE_KEY_REGISTER(viewport_transform),\n", ""),
    "drops-stream-out-layout": ("    PIPELINE_KEY_REGISTER(stream_out_layout),\n", ""),
    "drops-iterated-blend": ("    PIPELINE_KEY_REGISTER(iterated_blend),\n", ""),
    "count-one-short": ("sizeof(Maxwell3D::Regs::field) / sizeof(u32)", "sizeof(Maxwell3D::Regs::field) / sizeof(u32) - 1"),
    "fill-skips-last": ("method < range.first + range.count; ++method) {\n            table[method] = flag;",
                        "method + 1 < range.first + range.count; ++method) {\n            table[method] = flag;"),
    "fill-flag-ignored": ("table[method] = flag;", "table[method] = flag - flag;"),
    "listed-off-by-one": ("method < range.first + range.count) {\n            return true;",
                          "method <= range.first + range.count) {\n            return true;"),
    "lists-clear-color": ("    PIPELINE_KEY_REGISTER(stream_out_layout),\n",
                          "    PIPELINE_KEY_REGISTER(stream_out_layout),\n    PIPELINE_KEY_REGISTER(clear_color),\n"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, REL, TEST, "[pipeline-key]", MUTATIONS, OUT, "pipeline key mutants",
                                 sys.argv[1:], warnings=["-w", "-DFMT_HEADER_ONLY"],
                                 extra_includes=[FMT, ROOT / "tools/list-diag-harness/stub"], compile_args=["-O1"]))
