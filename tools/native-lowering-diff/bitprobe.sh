#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds and runs the bit probe of the native lowering (bitprobe.cpp says the method and its limits) over a dump,
# writing the per-sample lines and the per-opcode summary to <out>/bitprobe-<mode>.txt and the summary to stdout.
#
# Usage: sh tools/native-lowering-diff/bitprobe.sh <dump dir> [samples per opcode, default 30] [mode, default s1g1b1]
#   <dump dir>: python3 -I tools/dumps/shader_zip.py extract <dir> (docs/dumps/README.md), outside the repository.
#   LOWERING_PROBE_OUT: the output and build directory (default ${TMPDIR:-/tmp}/native-lowering-probe).
# Takes minutes (every sampled bit lowers its whole program again; one thread per core). Exit 2 on a build failure.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { echo "usage: $0 <dump dir> [samples per opcode] [mode]" >&2; exit 2; }
out=${LOWERING_PROBE_OUT:-"${TMPDIR:-/tmp}/native-lowering-probe"}
mode=${3:-s1g1b1}
mkdir -p "$out"
rm -f "$out/bitprobe"
${CXX:-g++} -std=c++20 -O2 -w -pthread -I "$here/../../src" "$here/bitprobe.cpp" -o "$out/bitprobe" ||
    { echo "build failed" >&2; exit 2; }
"$out/bitprobe" "$1" "${2:-30}" "$mode" > "$out/bitprobe-$mode.txt"
grep -v '^inst ' "$out/bitprobe-$mode.txt"
echo "# per-sample lines: $out/bitprobe-$mode.txt"
