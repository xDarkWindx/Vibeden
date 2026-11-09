#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# V1.1: builds src/tests/core/native_video_codec_name.cpp against the REAL native_video_codec_name.h (the parser the
# decoder's Configure uses): -O2 and ASan+UBSan, declared and random order (seeds 11, 12). Needs catch2 (apt).
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${NATIVE_VIDEO_NAME_OUT:-/tmp/native-video-name-harness}
mkdir -p "$out"
for build in o2 asan; do
    case "$build" in
        o2) flags="-O2";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
    esac
    rm -f "${out:?}/${build:?}"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Werror $flags -I "$root/src" \
        "$root/src/tests/core/native_video_codec_name.cpp" -lCatch2Main -lCatch2 -o "$out/$build"
    echo "== $build, declared order"
    "$out/$build" '[native-video-name]'
    for seed in 11 12; do
        echo "== $build, random order, seed $seed"
        "$out/$build" '[native-video-name]' --order rand --rng-seed "$seed"
    done
done
python3 -I "$root/tools/native-video-name-harness/configure_exit_check.py"
echo "native-video-name-harness: all runs passed"
