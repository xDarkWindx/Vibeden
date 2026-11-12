#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds src/tests/video_core/frame_stats_setting.cpp (also in tests.exe) against the REAL common/settings.h,
# settings.cpp and settings_common.cpp, and runs it: the FrameStats window option loaded from text (as the configuration
# loader does) and handed to ChooseWindow (as Recorder::Begin does), docs/ocarina-walk-design.md 26 (Walk-B6).
# settings.cpp needs fmt 10 (fetched once, as ir_suite.sh does) and reaches the logger and the file system, which the test
# never calls: the link ignores those unresolved symbols, so a case that reached them would crash, never pass. The
# production sources are not -Wextra clean on GCC, so warnings are off for this build.
# Needs g++, Catch2 3 and curl.
#
# Usage: sh tools/frame-stats-harness/setting.sh
# Env:   FRAME_STATS_SETTING_OUT  build directory (default ${TMPDIR:-/tmp}/frame-stats-setting)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
out=${FRAME_STATS_SETTING_OUT:-"${TMPDIR:-/tmp}/frame-stats-setting"}
mkdir -p "$out/fmtinc/fmt"
if [ ! -f "$out/fmtinc/fmt/format.h" ]; then
    for f in args.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h std.h xchar.h; do
        curl -sS -f -m 60 -o "$out/fmtinc/fmt/$f" "https://raw.githubusercontent.com/fmtlib/fmt/10.2.1/include/fmt/$f"
    done
fi
${CXX:-g++} -std=c++20 -w -O1 -pthread -DFMT_HEADER_ONLY -I "$out/fmtinc" -I "$root/src" \
    "$root/src/tests/video_core/frame_stats_setting.cpp" "$root/src/common/settings.cpp" "$root/src/common/settings_common.cpp" \
    -Wl,--unresolved-symbols=ignore-all -lCatch2Main -lCatch2 -o "$out/fss"
"$out/fss" "[frame_stats_setting]"
