#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds the pure tests of the GPU-written command lists, stage 1 (docs/gpu-produced-data-plan.md 15.13 and 15.15),
# also in the emulator's test target, against the REAL headers: src/tests/video_core/gpu_written_pages.cpp
# (video_core/gpu_written_pages.h), src/tests/video_core/gpu_written_list.cpp (video_core/gpu_written_list.h) and
# src/tests/video_core/gpu_written_registry.cpp (video_core/buffer_cache/gpu_written_registry.h, with the real
# Common::RangeSet). -O2 and ASan+UBSan with _GLIBCXX_ASSERTIONS, in the declared order and in random
# order with the seeds 11 and 12. It does not cover the wiring in the buffer cache, the split or the DmaPusher.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${GPU_WRITTEN_LISTS_OUT:-"${TMPDIR:-/tmp}/gpu-written-lists-harness"}
mkdir -p "${out:?}"
CXX=${CXX:-g++}
tests="$here/../../src/tests/video_core"
src="$tests/gpu_written_pages.cpp $tests/gpu_written_list.cpp $tests/gpu_written_registry.cpp"
tags='[gpu-written-pages],[gpu-written-list],[gpu-written-registry]'
common="-std=c++20 -Wall -Wextra -Werror -I $here/../../src"
rm -f -- "${out:?}/gwl" "${out:?}/gwl-asan"
echo "== build: -O2"
$CXX $common -O2 $src -lCatch2Main -lCatch2 -o "$out/gwl"
echo "== build: -fsanitize=address,undefined, -D_GLIBCXX_ASSERTIONS"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -D_GLIBCXX_ASSERTIONS $src -lCatch2Main -lCatch2 -o "$out/gwl-asan"
for bin in gwl gwl-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin" "$tags"
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" "$tags" --order rand --rng-seed "$seed"
    done
done
total=$("$out/gwl" "$tags" --list-tests --verbosity quiet | grep -c . || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
echo "gpu-written-lists-harness: all runs passed"
