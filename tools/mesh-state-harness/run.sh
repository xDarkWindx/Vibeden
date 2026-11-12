#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# B4 steps 6 to 8 (docs/native-shader-gaps.md S15.44): src/video_core/mesh_state.h, mesh_draw.h and mesh_stats.h alone
# with their cases (src/tests/video_core/mesh_state.cpp, mesh_draw.cpp, mesh_stats.cpp), at -O2 and with ASan+UBSan, in declared and
# random order.
# Usage: sh tools/mesh-state-harness/run.sh. Needs g++ and Catch2 3. MESH_STATE_OUT sets the build directory.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${MESH_STATE_OUT:-"${TMPDIR:-/tmp}/mesh-state"}
mkdir -p "$out"
src="$root/src/tests/video_core/mesh_state.cpp $root/src/tests/video_core/mesh_draw.cpp $root/src/tests/video_core/mesh_stats.cpp"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -I "$root/src" $src -lCatch2Main -lCatch2 -o "$out/o2"
g++ -std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -I "$root/src" $src \
    -lCatch2Main -lCatch2 -o "$out/asan"
"$out/o2" '[mesh-state]'
"$out/o2" '[mesh-state]' --order rand --rng-seed 11
"$out/asan" '[mesh-state]' --order rand --rng-seed 12
