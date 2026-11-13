#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The leak verifier (leak_check.sh) over the programs the unit tests lower (native-shader-gaps.md S16.28): builds a test
# file of src/tests/video_core against the objects of tools/native-shader-harness/ir_suite.sh, with leak_capture.h
# forced in so every program its cases pass to LowerToMaxwell is written to a directory, runs the cases, and runs the
# verifier over what was captured. The cases' own results do not matter here (a case that crashes stops the capture
# of the cases after it: the count of captured programs is printed).
#
# Usage: sh tools/native-lowering-diff/leak_tests.sh [<test file>, default native_shader.cpp] [<Catch2 spec>] [modes]
#   LEAK_TESTS_OUT (default ${TMPDIR:-/tmp}/native-leak-tests): capture directory and binary; NATIVE_IR_OUT as ir_suite.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
test=${1:-native_shader.cpp}
spec=${2:-}
modes=${3:-s1g0b1,s1g1b1,s0g0b0}
out=${LEAK_TESTS_OUT:-"${TMPDIR:-/tmp}/native-leak-tests"}
ir=${NATIVE_IR_OUT:-"${TMPDIR:-/tmp}/native-ir"}
NATIVE_IR_BUILD_ONLY=1 sh "$root/tools/native-shader-harness/ir_suite.sh" > /dev/null
mkdir -p "$out"
rm -rf "$out/programs" "$out/tests"
mkdir -p "$out/programs"
flags="-std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I $ir/fmtinc -I $ir/spvinc -I $root/src -I $here"
g++ $flags -include "$here/leak_capture.h" -DLowerToMaxwell=LowerToMaxwellCaptured \
    -c "$root/src/tests/video_core/$test" -o "$out/tests.o"
g++ -o "$out/tests" "$out/tests.o" "$ir"/obj/*.o -lCatch2Main -lCatch2 -pthread -Wl,--unresolved-symbols=ignore-all
# One process per case: a case that crashes (code the harness does not link) does not stop the others' capture.
"$out/tests" --list-tests --verbosity quiet $spec | grep -v "^$" | sed "s/[],[\\]/\\\\&/g" | while IFS= read -r name; do
    LEAK_CAPTURE_DIR="$out/programs" "$out/tests" "$name" > /dev/null 2>&1 || true
done
echo "captured programs: $(ls "$out/programs" | wc -l)"
LEAK_OUT="$out/check" sh "$here/leak_check.sh" "$out/programs" "$modes"
