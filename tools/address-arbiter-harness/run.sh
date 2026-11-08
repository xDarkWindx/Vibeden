#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${K1_OUT:-/tmp/k1-harness}
mkdir -p "$out"
python3 -I "$root/tools/address-arbiter-harness/extract.py" "$out/k1_wrappers.h"
for build in o2 asan; do
    case "$build" in
        o2) flags="-O2";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
    esac
    rm -f "$out/$build"
    ${CXX:-g++} -std=c++20 -pthread -Wall -Wextra $flags -I "$root/src" "$root/src/tests/core/address_arbiter_contract.cpp" -lCatch2Main -lCatch2 -o "$out/$build"
    rm -f "$out/wrappers-$build"
    ${CXX:-g++} -std=c++20 -pthread -Wall -Wextra $flags -DK1_WRAPPER_EXTRACT -I "$out" -I "$root/src" "$root/src/tests/core/address_arbiter_wrappers.cpp" -lCatch2Main -lCatch2 -o "$out/wrappers-$build"
    for seed in 1 11 12; do
        "$out/$build" '[k1]' --order rand --rng-seed "$seed"
        "$out/wrappers-$build" '[k1-wrapper]' --order rand --rng-seed "$seed"
    done
done
