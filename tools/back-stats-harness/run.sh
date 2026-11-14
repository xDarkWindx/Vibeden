#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Stats-B1 (docs/back-thread-split-plan.md 3.25, 3.26): builds tools/back-stats-harness/cases.cpp, which includes the REAL
# src/video_core/back_thread_stats.cpp (Report, BeginSession and the drain of the first report of a session) with the log
# captured, -O2 and ASan+UBSan, and runs each in the declared order and in random order with the seeds 11 and 12. The
# only symbol left undefined is Common::Log::FmtLogMessageImpl, which the test defines. It does not cover the callers
# (System, the renderers), the other threads that write `shared`, or the wiring in core.cpp.
# The levels of the report (docs/back-thread-split-plan.md 3.29, 3.30): the real parser, the lines of each level, the eight
# alarms, the header and the announcement, and one case that runs tools/perf-report (python3) on a basic report written as a
# log; the wiring of the [Mesh] program line in vk_pipeline_cache.cpp is not run.
# The production sources need fmt 10 (fetched once, as frame-stats-harness/setting.sh does) and are not -Wextra clean on GCC.
# Needs g++, Catch2 3, curl and python3.
#
# Usage: sh tools/back-stats-harness/run.sh
# Env:   BACK_STATS_OUT  build directory (default ${TMPDIR:-/tmp}/back-stats-harness)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${BACK_STATS_OUT:-"${TMPDIR:-/tmp}/back-stats-harness"}
mkdir -p "${out:?}/fmtinc/fmt"
if [ ! -f "$out/fmtinc/fmt/format.h" ]; then
    for f in args.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h std.h xchar.h; do
        curl -sS -f -m 60 -o "$out/fmtinc/fmt/$f" "https://raw.githubusercontent.com/fmtlib/fmt/10.2.1/include/fmt/$f"
    done
fi
CXX=${CXX:-g++}
common="-std=c++20 -w -pthread -DFMT_HEADER_ONLY -I $out/fmtinc -I $root/src"
rm -f -- "${out:?}/bsh" "${out:?}/bsh-asan"
echo "== build: -O2"
$CXX $common "-DBACK_STATS_ROOT=\"$root\"" -O2 "$here/cases.cpp" -lCatch2Main -lCatch2 -o "$out/bsh"
echo "== build: -fsanitize=address,undefined"
$CXX $common "-DBACK_STATS_ROOT=\"$root\"" -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all "$here/cases.cpp" -lCatch2Main -lCatch2 -o "$out/bsh-asan"
for bin in bsh bsh-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin" '[back-stats]'
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" '[back-stats]' --order rand --rng-seed "$seed"
    done
done
total=$("$out/bsh" '[back-stats]' --list-tests --verbosity quiet | grep -c '^BackStats ' || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
echo "back-stats-harness: all runs passed"
