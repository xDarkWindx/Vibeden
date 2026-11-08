#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# O1c: builds src/tests/core/nx2_sysmix_ring.cpp (the Catch2 file the emulator's test target also builds) against the real
# src/core/hle/service/audio/nx2_sysmix_ring.h, with -O2 and ASan+UBSan, declared order and random order (seeds 11 and 12).
# Needs Catch2 3. lifecycle.sh also exercises the real service header with deterministic collaborators.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${NX2_AUDIO_OUT:-/tmp/nx2-audio-harness}
src=${NX2_AUDIO_SRC:-$root/src}
mkdir -p "$out"
for build in o2 asan; do
    case "$build" in
        o2) flags="-O2";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
    esac
    rm -f "$out/$build"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Werror $flags -I "$src" "$root/src/tests/core/nx2_sysmix_ring.cpp" -lCatch2Main -lCatch2 -o "$out/$build"
    echo "== $build, declared order"
    "$out/$build" '[nx2-audio]'
    for seed in 11 12; do
        echo "== $build, random order, seed $seed"
        "$out/$build" '[nx2-audio]' --order rand --rng-seed "$seed"
    done
done
sh "$root/tools/nx2-audio-harness/lifecycle.sh"
echo "nx2-audio-harness: all runs passed"
