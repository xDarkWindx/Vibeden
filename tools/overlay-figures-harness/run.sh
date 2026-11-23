#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Overlay-B1 (docs/performance-roadmap.md 7.1): builds src/tests/common/overlay_figures.cpp (the Catch2 file the emulator's
# test target builds) against the REAL src/common/overlay_figures.h (pure, no stand-in), optimised and with ASan+UBSan,
# and runs each build in declared order and in random order with seeds 11 and 12. Does not cover the overlay that feeds
# FrameCapture. Needs g++ and Catch2 3. Mutants: python3 tools/overlay-figures-harness/mutants.py.
# The thread rows (common/thread_budget.{h,cpp}, common/thread_budget_view.h) build in the same binaries through
# thread_budget_unit.cpp (the REAL .cpp and src/tests/common/thread_budget.cpp), plus a TSan build: the view's figures,
# and on Linux real threads (a burner, a sleeper, a spinner inside the spin edges, a thread that ends and is born again).
# Does not cover the overlay, the main window nor the spin edges in the GPU threads' loops. Mutants: thread_mutants.py.
#
# Usage: sh tools/overlay-figures-harness/run.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${OVERLAY_FIGURES_OUT:-"${TMPDIR:-/tmp}/overlay-figures-harness"}
mkdir -p "$out"
CXX=${CXX:-g++}
src="$root/src/tests/common/overlay_figures.cpp $here/thread_budget_unit.cpp"
common="-std=c++20 -Wall -Wextra -Werror -pthread -I $root/src"
libs="-lCatch2Main -lCatch2"
rm -f "$out/ovl" "$out/ovl-asan" "$out/ovl-tsan"
# shellcheck disable=SC2086
$CXX $common -O2 $src $libs -o "$out/ovl"
# shellcheck disable=SC2086
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $src $libs -o "$out/ovl-asan"
# shellcheck disable=SC2086
$CXX $common -O1 -g -fsanitize=thread $src $libs -o "$out/ovl-tsan"
for bin in ovl ovl-asan ovl-tsan; do
    echo "== run: $bin, declared order"
    "$out/$bin"
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" --order rand --rng-seed "$seed"
    done
done
total=$("$out/ovl" --list-tests --verbosity quiet | grep -c '^Overlay' || true)
threads=$("$out/ovl" --list-tests --verbosity quiet | grep -c '^Overlay threads' || true)
echo "== cases: $total listed, $threads of them thread rows"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
[ "$threads" -gt 0 ] || { echo "FAIL: no thread-row case listed" >&2; exit 1; }
echo "overlay-figures-harness: all runs passed"
