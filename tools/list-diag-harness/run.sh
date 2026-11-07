#!/bin/sh -e

# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds src/tests/video_core/list_diag.cpp (the same Catch2 file the emulator's test target
# builds) three times (optimised, ThreadSanitizer, AddressSanitizer + UndefinedBehaviorSanitizer)
# and runs each build, each at both grains of the dirty manager (4 B, the default; 64 B, legacy-64, explicit).
# It includes the REAL src/video_core/list_diag/*.h and src/core/gpu_dirty_memory_manager.h; the
# only stand-ins are a stub of core/device_memory_manager.h (the page size) and a log sink.
# Needs Catch2 3 (libcatch2-dev) and Boost (libboost-dev, for the real Common::RangeSet).
#
# Usage: tools/list-diag-harness/run.sh [stress-notices-per-core]
# Default: 3000 notices per core for the optimised build; the sanitizer builds use a fifth.

# The shebang's -e does not apply when the script is run as "sh run.sh"; set it here so a failing build
# or test always stops the script with a non-zero status instead of reaching the success line.
set -e

# Historical grain runs must not inherit a registry override or a merge alias.
unset EDEN_POLICY EDEN_HELD_WRITE_MERGE

here=$(cd "$(dirname "$0")" && pwd)
out=${LIST_DIAG_OUT:-"${TMPDIR:-/tmp}/list-diag-harness"}
mkdir -p "$out"

notices=${1:-3000}
san_notices=$((notices / 5))
[ "$san_notices" -gt 0 ] || san_notices=1

CXX=${CXX:-g++}
common="-std=c++20 -Wall -Wextra -Werror -pthread -I $here/stub -I $here/../../src"
src="$here/../../src/tests/video_core/list_diag.cpp $here/sink_stub.cpp"
libs="-lCatch2Main -lCatch2"

rm -f "$out/ldh" "$out/ldh-tsan" "$out/ldh-asan"
echo "== build: -O2"
$CXX $common -O2 $src $libs -o "$out/ldh"
echo "== build: -fsanitize=thread"
$CXX $common -O1 -g -fsanitize=thread $src $libs -o "$out/ldh-tsan"
echo "== build: -fsanitize=address,undefined"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $src $libs -o "$out/ldh-asan"

# Each build runs the battery at BOTH grains of the dirty manager: the default (4 B, a transformation of 128 B; the variable unset)
# and legacy-64 (EDEN_DIRTY_GRAIN=64: 64 B, 2 KiB). The tests whose subject is one grain construct it explicitly; the others
# follow the variable (docs/t4-coherence-fix-plan.md, revision 5).
run_both() {
    label=$1
    shift
    echo
    echo "== run: $label, grain 4 B (default, EDEN_DIRTY_GRAIN unset)"
    env -u EDEN_DIRTY_GRAIN "$@"
    echo
    echo "== run: $label, grain 64 B (legacy-64, EDEN_DIRTY_GRAIN=64)"
    env EDEN_DIRTY_GRAIN=64 "$@"
}

run_both "-O2 ($notices stress notices per core)" env LIST_DIAG_STRESS_NOTICES="$notices" "$out/ldh"

run_both "tsan ($san_notices stress notices per core)" env LIST_DIAG_STRESS_NOTICES="$san_notices" \
    TSAN_OPTIONS="halt_on_error=1 exitcode=66 ${TSAN_OPTIONS:-}" "$out/ldh-tsan"

run_both "asan+ubsan ($san_notices stress notices per core)" env LIST_DIAG_STRESS_NOTICES="$san_notices" \
    ASAN_OPTIONS="halt_on_error=1 detect_leaks=1 ${ASAN_OPTIONS:-}" \
    UBSAN_OPTIONS="halt_on_error=1 print_stacktrace=1 ${UBSAN_OPTIONS:-}" "$out/ldh-asan"

# The battery must not depend on the order in which the tests run (the diagnostic used to need "nothing allocated" to run before the
# first test that allocated it): the -O2 build runs again in random order, with two fixed seeds, at both grains.
for seed in 11 12; do
    echo
    echo "== run: -O2, random order (seed $seed), grain 4 B (default, EDEN_DIRTY_GRAIN unset)"
    env -u EDEN_DIRTY_GRAIN LIST_DIAG_STRESS_NOTICES="$notices" "$out/ldh" --order rand --rng-seed "$seed"
    echo
    echo "== run: -O2, random order (seed $seed), grain 64 B (legacy-64, EDEN_DIRTY_GRAIN=64)"
    env EDEN_DIRTY_GRAIN=64 LIST_DIAG_STRESS_NOTICES="$notices" "$out/ldh" --order rand --rng-seed "$seed"
done

echo
echo "all three builds passed every test at both grains without sanitizer reports"
