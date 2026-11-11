#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds src/tests/video_core/gpu_timestamp.cpp (the same Catch2 file the emulator's test target builds) against the
# REAL src/video_core/gpu_timestamp.h (docs/ocarina-walk-design.md 9.1, P-1), -O2 and ASan+UBSan, and runs each in the
# declared order and in random order with the seeds 11 and 12. The header is pure: no stand-in. It does not cover the
# wiring in GPU::Impl (channel init, present, GetTicks) nor the policy, which tools/policy-harness covers.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${GPU_TIMESTAMP_OUT:-"${TMPDIR:-/tmp}/gpu-timestamp-harness"}
mkdir -p "${out:?}"
CXX=${CXX:-g++}
src="$here/../../src/tests/video_core/gpu_timestamp.cpp"
common="-std=c++20 -Wall -Wextra -Werror -I $here/../../src"
rm -f -- "${out:?}/gts" "${out:?}/gts-asan"
echo "== build: -O2"
$CXX $common -O2 $src -lCatch2Main -lCatch2 -o "$out/gts"
echo "== build: -fsanitize=address,undefined"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $src -lCatch2Main -lCatch2 -o "$out/gts-asan"
for bin in gts gts-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin" '[gpu-timestamp]'
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" '[gpu-timestamp]' --order rand --rng-seed "$seed"
    done
done
total=$("$out/gts" '[gpu-timestamp]' --list-tests --verbosity quiet | grep -c 'GPU timestamp' || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
echo "gpu-timestamp-harness: all runs passed"
