#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds tools/native-s7-probe/s7_probe.cpp against the frontend objects of tools/native-shader-harness/ir_suite.sh
# and runs one Catch2 spec on a dumped native program. The dumps are the user's files and are not in the repository.
# Usage: S7_BIN=<dump.bin> [S7_FROM=4330] [S7_LIST=0,59,60 S7_N=1 S7_STEP=1] sh tools/native-s7-probe/run.sh '[s7gen]'
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
out=${NATIVE_IR_OUT:-"${TMPDIR:-/tmp}/native-ir"}
NATIVE_IR_OUT="$out" NATIVE_IR_BUILD_ONLY=1 sh "$root/tools/native-shader-harness/ir_suite.sh"
g++ -std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I "$out/fmtinc" -I "$out/spvinc" -I "$root/src" -c "$here/s7_probe.cpp" -o "$out/s7_probe.o"
g++ -o "$out/s7_probe" "$out/s7_probe.o" "$out"/obj/*.o -lCatch2Main -lCatch2 -pthread -Wl,--unresolved-symbols=ignore-all 2> "$out/s7_link.log" ||
    { cat "$out/s7_link.log"; exit 1; }
"$out/s7_probe" "${1:-[s7run]}"
