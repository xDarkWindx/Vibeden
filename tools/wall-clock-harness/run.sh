#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# docs/draw-path-plan.md 19.1: builds src/tests/common/wall_clock.cpp with the real src/common/cpu_features.cpp,
# src/common/x64/rdtsc.cpp and src/common/steady_clock.cpp (-O2 and ASan+UBSan) and runs it. It does not cover
# CoreTiming::GetGuestClockTicks nor the policy (policy-harness covers the registry) nor the JIT callbacks.
# The case starts the process-wide wall clock, which may time the TSC for 100 ms on a host without CPUID leaf 0x15.
# x86-64 only (it defines ARCHITECTURE_x86_64 as the build does); the production sources are not -Wextra clean. Needs g++ and Catch2 3.
#
# Usage: sh tools/wall-clock-harness/run.sh
# Env:   WALL_CLOCK_OUT  build directory (default ${TMPDIR:-/tmp}/wall-clock-harness)
#        WALL_CLOCK_OVERLAY  a directory searched before src/ (mutants.sh puts a changed copy of a file there)
#        WALL_CLOCK_CPU_FEATURES  path of cpu_features.cpp to build (default: the real one)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${WALL_CLOCK_OUT:-"${TMPDIR:-/tmp}/wall-clock-harness"}
mkdir -p "${out:?}"
CXX=${CXX:-g++}
overlay=${WALL_CLOCK_OVERLAY:-"$out/no-overlay"}
mkdir -p "$overlay"
cpu_features=${WALL_CLOCK_CPU_FEATURES:-"$root/src/common/cpu_features.cpp"}
common="-std=c++20 -w -pthread -DARCHITECTURE_x86_64 -I $overlay -I $root/src"
srcs="$root/src/tests/common/wall_clock.cpp $cpu_features $root/src/common/x64/rdtsc.cpp $root/src/common/steady_clock.cpp"
rm -f -- "${out:?}/wch" "${out:?}/wch-asan"
echo "== build: -O2"
$CXX $common -O2 $srcs -lCatch2Main -lCatch2 -o "$out/wch"
echo "== build: ASan+UBSan"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $srcs -lCatch2Main -lCatch2 -o "$out/wch-asan"
for bin in wch wch-asan; do
    echo "== run: $bin"
    "$out/$bin" '[wall-clock]'
done
total=$("$out/wch" '[wall-clock]' --list-tests --verbosity quiet | grep -c '^wall clock' || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
echo "wall-clock-harness: all runs passed"
