#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Real AV1 adapter and backend against the selected AV1 package. No emulator, GPU or converter changes.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${NATIVE_AV1_OUT:-/tmp/native-av1-harness}
: "${NATIVE_AV1_FFMPEG:?set NATIVE_AV1_FFMPEG to the unpacked Takoroka FFmpeg AV1 package}"
mkdir -p "$out"
for build in o2 asan; do
    case "$build" in o2) flags="-O2";; asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";; esac
    rm -f "$out/$build"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Werror $flags -I "$root/src" -I "$NATIVE_AV1_FFMPEG/include" \
        "$root/src/tests/video_core/native_av1.cpp" "$root/src/video_core/host1x/native_av1_decoder.cpp" \
        -Wl,--start-group "$NATIVE_AV1_FFMPEG/lib/libavcodec.a" "$NATIVE_AV1_FFMPEG/lib/libavutil.a" \
        "$NATIVE_AV1_FFMPEG/lib/libswresample.a" -Wl,--end-group \
        -l:libva.so.2 -l:libva-drm.so.2 -l:libva-x11.so.2 -l:libX11.so.6 -l:libdrm.so.2 -l:libz.so.1 \
        -lCatch2Main -lCatch2 -lm -ldl -pthread -o "$out/$build"
    for seed in 1 11 12; do
        echo "== native AV1 $build seed $seed"
        "$out/$build" '[native-av1]' --order rand --rng-seed "$seed"
    done
done
