#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Leak verifier of the native lowering (leak_check.cpp says the method, the verdicts and the limits; native-shader-gaps.md
# S16.20.2 guard 2, S16.28): over the native programs of a directory, whether a native register inside the lowering's
# reserve reaches the lowered words unprotected, found by substitution and decoding, without the lowering's operand
# declaration or the reference's table as oracle. Per mode, one line per leak, then one line per native opcode.
#
# Usage: sh tools/native-lowering-diff/leak_check.sh <dir> [modes, default s1g0b1,s1g1b1] [<tree>]
#   <dir>: python3 -I tools/dumps/shader_zip.py extract <dir> (docs/dumps/README.md), or leak_tests.sh's capture.
#   <tree>: the tree whose lowering is checked (default this one; a worktree of another commit for a control).
#   LEAK_OUT (default ${TMPDIR:-/tmp}/native-leak-check): build directory; the report is <out>/leak-<modes>.txt.
#   LEAK_FIELDS, LEAK_SAMPLES, LEAK_FORM_BITS: see leak_check.cpp. Exit 2 on a build failure; minutes (the dump:
#   about 4 minutes per mode on 4 cores).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { echo "usage: $0 <dir> [modes] [<tree>]" >&2; exit 2; }
modes=${2:-s1g0b1,s1g1b1}
tree=${3:-"$here/../.."}
out=${LEAK_OUT:-"${TMPDIR:-/tmp}/native-leak-check"}
mkdir -p "$out"
rm -f "$out/leak_check"
${CXX:-g++} -std=c++20 -O2 -w -pthread -I "$here" -I "$tree/src" "$here/leak_check.cpp" -o "$out/leak_check" ||
    { echo "build failed" >&2; exit 2; }
"$out/leak_check" "$1" "$modes" > "$out/leak-$modes.txt"
grep -v '^leak ' "$out/leak-$modes.txt" | grep -v '^opcode .* leak 0 in' || true
echo "# report: $out/leak-$modes.txt"
