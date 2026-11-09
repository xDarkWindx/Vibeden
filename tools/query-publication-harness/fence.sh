#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# 7.5.11 B2: builds src/tests/video_core/fence_manager_deferred.cpp against the REAL video_core/fence_manager.h with stand-ins
# for the GPU, settings and diagnostics (stub/): -O2, ASan+UBSan and TSan, declared and random order (seeds 11, 12).
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
here=$root/tools/query-publication-harness
out=${QUERY_PUBLICATION_OUT:-/tmp/query-publication-harness}
mkdir -p "$out"
for build in o2 asan tsan; do
    case "$build" in
        o2) flags="-O2";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
        tsan) flags="-O1 -g -fsanitize=thread";;
    esac
    rm -f "${out:?}/fence-${build:?}"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Wno-unused-parameter -pthread $flags -I "$here/stub" -I "$root/src" \
        "$root/src/tests/video_core/fence_manager_deferred.cpp" \
        "$root/src/tests/video_core/fence_shutdown.cpp" -lCatch2Main -lCatch2 -o "$out/fence-$build"
    echo "== fence $build, declared order"
    "$out/fence-$build" '[fence-deferred]'
    for seed in 11 12; do
        echo "== fence $build, random order, seed $seed"
        "$out/fence-$build" '[fence-deferred]' --order rand --rng-seed "$seed"
    done
done
echo "fence harness: all runs passed"
