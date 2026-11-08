#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Complete nx2_audio_services.h with deterministic collaborators; not an IPC/kernel or host sink integration test.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root="$here/../.."
out=${NX2_AUDIO_LIFECYCLE_OUT:-/tmp/nx2-audio-lifecycle}
mkdir -p "$out"
for build in o2 asan; do
    case "$build" in
        o2) flags="-O2";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
    esac
    rm -f "$out/$build"
    ${CXX:-g++} -std=c++20 -Wall -Wextra $flags -I "$here/fakes" -I "$root/src" "$here/lifecycle.cpp" -lCatch2Main -lCatch2 -o "$out/$build"
    for seed in 1 11 12; do
        echo "== lifecycle $build seed $seed"
        "$out/$build" '[nx2-audio-lifecycle]' --order rand --rng-seed "$seed"
    done
done
