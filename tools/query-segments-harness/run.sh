#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${QUERY_SEGMENTS_OUT:-/tmp/query-segments-harness}
mkdir -p "$out"
for mode in o2 asan tsan; do
    case "$mode" in
        o2) flags='-O2';;
        asan) flags='-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all';;
        tsan) flags='-O1 -g -fsanitize=thread';;
    esac
    rm -f "$out/$mode"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Werror -pthread $flags -I "$root/src" \
        "$root/src/tests/video_core/query_segments.cpp" -lCatch2Main -lCatch2 -o "$out/$mode"
    "$out/$mode" '[query-segments]'
    for seed in 11 12; do
        "$out/$mode" '[query-segments]' --order rand --rng-seed "$seed"
    done
    rm -f "$out/progress-$mode"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Werror -Wno-unused-parameter -pthread $flags \
        -I "$root/tools/query-publication-harness/stub" -I "$root/src" \
        "$root/tools/query-segments-harness/progress.cpp" -lCatch2Main -lCatch2 -o "$out/progress-$mode"
    "$out/progress-$mode" '[query-segments-progress]'
    for seed in 11 12; do
        "$out/progress-$mode" '[query-segments-progress]' --order rand --rng-seed "$seed"
    done
done
