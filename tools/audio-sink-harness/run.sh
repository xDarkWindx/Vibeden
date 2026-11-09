#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# G1.1: builds src/tests/core/audio_sink_cleanup.cpp against the REAL sink_info_base/device_sink_info/circular_buffer_sink_info
# and upsampler_manager sources, -O2 and ASan+UBSan, declared and random order (seeds 11, 12). Needs catch2, libfmt-dev, libboost-dev.
# SINK_SRC_OVERRIDE=<file> replaces circular_buffer_sink_info.cpp (used by mutants.sh).
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
here=$root/tools/audio-sink-harness
out=${AUDIO_SINK_OUT:-/tmp/audio-sink-harness}
r=$root/src/audio_core/renderer
circ=${SINK_SRC_OVERRIDE:-$r/sink/circular_buffer_sink_info.cpp}
mkdir -p "$out"
for build in o2 asan; do
    case "$build" in
        o2) flags="-O2";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
    esac
    rm -f "$out/$build"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Wno-unused-parameter -pthread $flags -I "$root/src" \
        "$root/src/tests/core/audio_sink_cleanup.cpp" "$circ" "$r/sink/device_sink_info.cpp" "$r/sink/sink_info_base.cpp" \
        "$r/upsampler/upsampler_manager.cpp" "$here/pool_mapper_stub.cpp" -lCatch2Main -lCatch2 -o "$out/$build"
    echo "== $build, declared order"
    "$out/$build" '[audio-sink]'
    for seed in 11 12; do
        echo "== $build, random order, seed $seed"
        "$out/$build" '[audio-sink]' --order rand --rng-seed "$seed"
    done
done
echo "audio-sink-harness: all runs passed"
