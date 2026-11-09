#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# 7.5.13: builds src/tests/video_core/query_publication.cpp against the REAL video_core/query_cache/query_publication.h and
# query_base.h: -O2, ASan+UBSan and TSan, declared order and random order (seeds 11, 12). Needs catch2 (apt) and libboost-dev.
# QUERY_PUBLICATION_SRC=<dir> puts a directory with a modified copy of the headers before src/ (used by mutants.py).
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${QUERY_PUBLICATION_OUT:-/tmp/query-publication-harness}
mkdir -p "$out"
for build in o2 asan tsan; do
    case "$build" in
        o2) flags="-O2";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
        tsan) flags="-O1 -g -fsanitize=thread";;
    esac
    rm -f "${out:?}/${build:?}"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Wno-unused-parameter -pthread $flags -I "$root/src" \
        "$root/src/tests/video_core/query_publication.cpp" -lCatch2Main -lCatch2 -o "$out/$build"
    echo "== $build, declared order"
    "$out/$build" '[query-publication]'
    for seed in 11 12; do
        echo "== $build, random order, seed $seed"
        "$out/$build" '[query-publication]' --order rand --rng-seed "$seed"
    done
done
sh "$root/tools/query-publication-harness/fence.sh"
echo "query-publication-harness: all runs passed"
