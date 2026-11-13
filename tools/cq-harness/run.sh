#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud run of the cases of the hot path items of docs/perf-ledger.md 9.2, the same Catch2 files the emulator's test
# target builds:
#  - CQ4: src/tests/common/page_filtered_range_set.cpp against the REAL common/page_filtered_range_set.h and
#    common/range_sets.inc (Boost.ICL): the page map against the plain range set.
# -O2 and ASan+UBSan, in the declared order and in random order with the seeds 11 and 12. It does NOT cover the wiring:
# the buffer cache's calls (IsRegionGpuModified, the writers of gpu_modified_ranges).
# Needs Catch2 3, libboost-dev and Python 3 for mutants.py.
#
# Usage: sh tools/cq-harness/run.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${CQ_OUT:-"${TMPDIR:-/tmp}/cq-harness"}
mkdir -p "${out:?}"
CXX=${CXX:-g++}
libs="-lCatch2Main -lCatch2"
pfr="$root/src/tests/common/page_filtered_range_set.cpp"
rm -f -- "$out"/pfr "$out"/pfr-asan
echo "== build: -O2"
$CXX -std=c++20 -Wall -Wextra -Werror -I "$root/src" -O2 "$pfr" $libs -o "$out/pfr"
echo "== build: -fsanitize=address,undefined"
san="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -D_GLIBCXX_ASSERTIONS"
$CXX -std=c++20 -Wall -Wextra -Werror -I "$root/src" $san "$pfr" $libs -o "$out/pfr-asan"
for bin in pfr pfr-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin"
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" --order rand --rng-seed "$seed"
    done
done
for bin in pfr; do
    n=$("$out/$bin" --list-tests --verbosity quiet | grep -c . || true)
    echo "== cases in $bin: $n listed"
    [ "$n" -gt 0 ] || { echo "FAIL: no case listed in $bin" >&2; exit 1; }
done
echo "cq-harness: all runs passed"
