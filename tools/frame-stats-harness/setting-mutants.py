# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for Walk-B6 (docs/ocarina-walk-design.md 26): the FrameStats window option reaches ChooseWindow raw.

Mutates a COPY of src/common/settings.h; the test (src/tests/video_core/frame_stats_setting.cpp), settings.cpp and
settings_common.cpp are built against it in one command (tools/common/header_mutants.py), and every [frame_stats_setting]
case runs alone. Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2. Needs the fmt 10 headers that
setting.sh fetches (run it once first)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

TMP = Path(os.environ.get("TMPDIR", "/tmp"))
OUT = Path(os.environ.get("FRAME_STATS_SETTING_MUTANTS_OUT", TMP / "frame-stats-setting-mutants"))
FMT = Path(os.environ.get("FRAME_STATS_SETTING_OUT", TMP / "frame-stats-setting")) / "fmtinc"
REL = "common/settings.h"
DECLARATION = '    Setting<u32> frame_stats_window_s{linkage, 4, "frame_stats_window_s", Category::Debugging};'
MUTATIONS = {
    # The range back on the Setting: 0 and 31 are clamped on load to 1 and 30 before the session sees them.
    "range-on-the-setting": (DECLARATION,
                             '    Setting<u32, true> frame_stats_window_s{linkage, 4, 1, 30, "frame_stats_window_s", Category::Debugging};'),
    "default-not-four": (DECLARATION, '    Setting<u32> frame_stats_window_s{linkage, 5, "frame_stats_window_s", Category::Debugging};'),
}

if __name__ == "__main__":
    if not (FMT / "fmt" / "format.h").exists():
        print(f"EXECUTOR ERROR: no fmt 10 headers in {FMT}: run setting.sh first", file=sys.stderr)
        sys.exit(2)
    argv = sys.argv[1:]
    unknown = set(argv) - set(MUTATIONS)
    if unknown:
        print(f"EXECUTOR ERROR: unknown mutation: {unknown}", file=sys.stderr)
        sys.exit(2)
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / REL, REL, ROOT / "src/tests/video_core/frame_stats_setting.cpp",
                                 "[frame_stats_setting]", MUTATIONS, OUT, "frame stats setting mutants", argv,
                                 warnings=["-w", "-DFMT_HEADER_ONLY"], extra_includes=[FMT], compile_args=["-O1"],
                                 link_args=[str(ROOT / "src/common/settings.cpp"), str(ROOT / "src/common/settings_common.cpp"),
                                            "-Wl,--unresolved-symbols=ignore-all"]))
