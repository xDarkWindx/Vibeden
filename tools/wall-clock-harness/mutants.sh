#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Mutations of the guest counter read (docs/draw-path-plan.md 19.1): each is applied to a scratch copy, built with run.sh's
# flags (-O2 only) and must make [wall-clock] fail by an assertion; a control without mutation must pass.
# Usage: sh tools/wall-clock-harness/mutants.sh        Env: WALL_CLOCK_MUTANTS_OUT (default ${TMPDIR:-/tmp}/wall-clock-mutants)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${WALL_CLOCK_MUTANTS_OUT:-"${TMPDIR:-/tmp}/wall-clock-mutants"}
CXX=${CXX:-g++}
mkdir -p "${out:?}"
build_and_run() { # name cpu_features.cpp overlay
    $CXX -std=c++20 -w -pthread -DARCHITECTURE_x86_64 -O2 -I "$3" -I "$root/src" \
        "$root/src/tests/common/wall_clock.cpp" "$2" "$root/src/common/x64/rdtsc.cpp" "$root/src/common/steady_clock.cpp" \
        -lCatch2Main -lCatch2 -o "$out/$1"
    "$out/$1" '[wall-clock]' >"$out/$1.log" 2>&1
}
mutate() { # name file(relative to src/common) sed-expression
    name=$1
    dir="$out/$name-tree"
    rm -rf -- "${dir:?}"
    mkdir -p "$dir/common/x64"
    cp "$root/src/common/cpu_features.cpp" "$dir/cpu_features.cpp"
    cp "$root/src/common/x64/rdtsc.h" "$dir/common/x64/rdtsc.h"
    case $2 in
        cpu_features.cpp) target="$dir/cpu_features.cpp" ;;
        x64/rdtsc.h) target="$dir/common/x64/rdtsc.h" ;;
    esac
    sed -i "$3" "$target"
    if cmp -s "$target" "$root/src/common/$2"; then echo "FAIL: mutation $name changed nothing" >&2; exit 2; fi
    if build_and_run "$name" "$dir/cpu_features.cpp" "$dir"; then
        echo "FAIL: mutation $name survived" >&2
        exit 1
    fi
    if ! grep -q "FAILED" "$out/$name.log"; then echo "FAIL: mutation $name died without an assertion failure" >&2; exit 2; fi
    echo "mutation $name: killed by an assertion"
}
echo "== control, no mutation"
build_and_run control "$root/src/common/cpu_features.cpp" "$out"
echo "control: passed"
mutate guest-uses-gpu-factor cpu_features.cpp 's/return MultiplyHigh(s64(Common::X64::RDTSC()), cntpct_rdtsc_factor);/return MultiplyHigh(s64(Common::X64::RDTSC()), gputick_rdtsc_factor);/'
mutate guest-drops-scale cpu_features.cpp 's/return MultiplyHigh(s64(Common::X64::RDTSC()), cntpct_rdtsc_factor);/return s64(Common::X64::RDTSC());/'
mutate guest-ns-epoch-shift cpu_features.cpp 's/return MultiplyHigh(s64(Common::X64::RDTSC()), cntpct_rdtsc_factor);/return MultiplyHigh(s64(Common::X64::RDTSC()) - 1000000000000LL, cntpct_rdtsc_factor);/'
mutate rdtsc-constant x64/rdtsc.h '/static inline u64 RDTSC() {/,/^}/ s/return (edx << 32) | eax;/return 12345;/'
mutate rdtsc-halved x64/rdtsc.h '/static inline u64 RDTSC() {/,/^}/ s/return (edx << 32) | eax;/return ((edx << 32) | eax) >> 1;/'
echo "wall-clock mutants: all killed, control passed"
