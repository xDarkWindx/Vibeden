#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# Real methods extracted afresh; fake allocation, driver and guest-memory sinks. No multi-GiB GPU allocation.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root="$here/../.."
out=${STORAGE_CACHE_OUT:-/tmp/storage-cache-harness}
mkdir -p "$out"
python3 "$here/extract.py" "$out/recipes.h"
for build in opt asan; do
    flags=-O2
    if [ "$build" = asan ]; then flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"; fi
    rm -f "$out/$build"
    ${CXX:-g++} -std=c++20 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-tautological-compare -DFMT_HEADER_ONLY $flags -I "$out" -I "$root/src" -I "${FMT_INCLUDE:-/tmp/native-ir/fmtinc}" "$here/cases.cpp" -lCatch2Main -lCatch2 -pthread -o "$out/$build"
    # verify: EDEN_BACK_THREAD_STATS=1,verify, every hit of a binding memo computed again and compared (inventory 7.9-D24;
    # the value 2 is the medium level since docs/back-thread-split-plan.md 3.29).
    for mode in off on verify; do
        for seed in 1 11 12; do
            echo "== $build stats=$mode seed=$seed"
            if [ "$mode" = on ]; then
                EDEN_BACK_THREAD_STATS=1 "$out/$build" --order rand --rng-seed "$seed"
            elif [ "$mode" = verify ]; then
                EDEN_BACK_THREAD_STATS=1,verify "$out/$build" --order rand --rng-seed "$seed"
            else
                env -u EDEN_BACK_THREAD_STATS "$out/$build" --order rand --rng-seed "$seed"
            fi
        done
    done
done
