#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds src/tests/video_core/register_write_stats.cpp (also in the emulator's test target) against the REAL
# src/video_core/register_write_stats.h (D3, docs/ocarina-walk-design.md 9.3; statistics only), -O2 and ASan+UBSan,
# in the declared order and in random order with the seeds 11 and 12. It does not cover the counting in
# Maxwell3D::ProcessDirtyRegisters, the origin of the write nor the report line.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${REGISTER_WRITE_OUT:-"${TMPDIR:-/tmp}/register-write-harness"}
mkdir -p "${out:?}"
CXX=${CXX:-g++}
src="$here/../../src/tests/video_core/register_write_stats.cpp"
common="-std=c++20 -Wall -Wextra -Werror -I $here/../../src"
rm -f -- "${out:?}/rwh" "${out:?}/rwh-asan"
echo "== build: -O2"
$CXX $common -O2 $src -lCatch2Main -lCatch2 -o "$out/rwh"
echo "== build: -fsanitize=address,undefined, -D_GLIBCXX_ASSERTIONS"
# _GLIBCXX_ASSERTIONS: an index past the table (method == Methods) lands inside the same object, where ASan does not
# look; the bounds assertion of std::array aborts the run instead (Walk-D7, docs/ocarina-walk-design.md 16).
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -D_GLIBCXX_ASSERTIONS $src -lCatch2Main -lCatch2 -o "$out/rwh-asan"
for bin in rwh rwh-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin" '[register-writes]'
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" '[register-writes]' --order rand --rng-seed "$seed"
    done
done
total=$("$out/rwh" '[register-writes]' --list-tests --verbosity quiet | grep -c 'register writes' || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
echo "register-write-harness: all runs passed"
