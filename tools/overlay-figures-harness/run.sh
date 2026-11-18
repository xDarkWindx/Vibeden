#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Overlay-B1 (docs/performance-roadmap.md 7.1): builds src/tests/common/overlay_figures.cpp (the Catch2 file the emulator's
# test target builds) against the REAL src/common/overlay_figures.h (pure, no stand-in), optimised and with ASan+UBSan,
# and runs each build in declared order and in random order with seeds 11 and 12. Does not cover the overlay that feeds
# FrameCapture. Needs g++ and Catch2 3. Mutants: python3 tools/overlay-figures-harness/mutants.py.
#
# Usage: sh tools/overlay-figures-harness/run.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${OVERLAY_FIGURES_OUT:-"${TMPDIR:-/tmp}/overlay-figures-harness"}
mkdir -p "$out"
CXX=${CXX:-g++}
src="$root/src/tests/common/overlay_figures.cpp"
common="-std=c++20 -Wall -Wextra -Werror -pthread -I $root/src"
libs="-lCatch2Main -lCatch2"
rm -f "$out/ovl" "$out/ovl-asan"
$CXX $common -O2 "$src" $libs -o "$out/ovl"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all "$src" $libs -o "$out/ovl-asan"
for bin in ovl ovl-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin"
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" --order rand --rng-seed "$seed"
    done
done
total=$("$out/ovl" --list-tests --verbosity quiet | grep -c '^Overlay' || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
echo "overlay-figures-harness: all runs passed"
