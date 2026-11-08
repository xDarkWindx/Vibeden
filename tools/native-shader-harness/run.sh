#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud run of the pure-lowering cases of src/tests/video_core/native_shader.cpp ([red-type]): extracts the
# marked region into a standalone Catch2 TU and builds it against the real lower_to_maxwell.h. The rest of
# native_shader.cpp (IR evaluation, SPIR-V, Vulkan-adjacent code) runs only in tests.exe on Windows.
# Needs Catch2 3 and Python 3.
#
# The production header is not -Wextra/-Werror clean on GCC (its MSVC build is the reference), so only -Wall
# applies here, and only the generated test TU is held to a clean build.
#
# Usage: sh tools/native-shader-harness/run.sh
# Env:   NATIVE_SHADER_OUT  build directory (default ${TMPDIR:-/tmp}/native-shader-harness)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${NATIVE_SHADER_OUT:-"${TMPDIR:-/tmp}/native-shader-harness"}
CXX=${CXX:-g++}
mkdir -p "$out"
rm -f "$out/ns"
python3 "$here/extract.py" "$out/pure_lowering.cpp"
$CXX -std=c++20 -Wall -O1 -I "$here/../../src" "$out/pure_lowering.cpp" -lCatch2Main -lCatch2 -o "$out/ns"
"$out/ns" "[red-type]"
