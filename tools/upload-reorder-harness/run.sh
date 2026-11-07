#!/bin/sh -e

# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds src/tests/video_core/upload_reorder.cpp (the same Catch2 file the emulator's test target builds) twice (optimised, and
# AddressSanitizer + UndefinedBehaviorSanitizer) and runs each build in the declared order and in random order with the seeds 11 and 12
# (docs/t4-coherence-fix-plan.md, 10.5.8 and 10.5.13). It includes the REAL src/video_core/buffer_cache/upload_reorder_flow.h and
# usage_tracker.h; there is no stand-in: the model of the queue, the detector and the scripted environment live in the test file.
# Needs Catch2 3 (libcatch2-dev). One thread: no TSan (the D/W/G labels of the H2a script are labels, not concurrency).
#
# Usage: tools/upload-reorder-harness/run.sh [iterations-of-the-random-case]   (default 300)

set -e

here=$(cd "$(dirname "$0")" && pwd)
out=${UPLOAD_REORDER_OUT:-"${TMPDIR:-/tmp}/upload-reorder-harness"}
mkdir -p "$out"
iters=${1:-300}

CXX=${CXX:-g++}
src="$here/../../src/tests/video_core/upload_reorder.cpp"
common="-std=c++20 -Wall -Wextra -Werror -pthread -I $here/../../src"
libs="-lCatch2Main -lCatch2"

# The reset of the tracker must come only from UploadFlow::ResetFreeBuffers (the TickFrame recipe): the test file may mention the
# member only where it defines it, so no case can reset a buffer by hand.
n=$(grep -c 'ResetUsageTracking' "$src" || true)
if [ "$n" -ne 1 ]; then
    echo "FAIL: ResetUsageTracking appears $n times in the test file (expected: the definition only)" >&2
    exit 1
fi

rm -f "$out/urh" "$out/urh-asan"
echo "== build: -O2"
$CXX $common -O2 "$src" $libs -o "$out/urh"
echo "== build: -fsanitize=address,undefined"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all "$src" $libs -o "$out/urh-asan"

run() {
    label=$1
    shift
    echo
    echo "== run: $label"
    env UPLOAD_REORDER_ITERS="$iters" "$@"
}

for bin in urh urh-asan; do
    run "$bin, declared order, seed 1" UPLOAD_REORDER_SEED=1 "$out/$bin"
    run "$bin, random order, rng-seed 11" UPLOAD_REORDER_SEED=11 "$out/$bin" --order rand --rng-seed 11
    run "$bin, random order, rng-seed 12" UPLOAD_REORDER_SEED=12 "$out/$bin" --order rand --rng-seed 12
done

# Each [!shouldfail] case alone: exactly ONE assertion fails (the normative one) and Catch2 counts it as failed as expected.
# Since T4.3 (docs/t4-coherence-fix-plan.md, 11.6) the five known defects of the T4.2 are fixed and no case carries the tag: an empty
# list is the EXPECTED result. A failing listing still stops the script (the listing is captured first, under set -e; only the grep
# that filters it may find nothing).
echo
echo "== [!shouldfail] cases, each alone"
listing=$("$out/urh" --list-tests '[!shouldfail]' --verbosity quiet)
printf '%s\n' "$listing" | grep 'upload reorder\|detector' > "$out/tagged.txt" || true
tagged=0
while IFS= read -r c; do
    [ -n "$c" ] || continue
    tagged=$((tagged + 1))
    spec=$(printf '%s' "$c" | sed 's/,/\\,/g')
    res=$(env UPLOAD_REORDER_ITERS="$iters" "$out/urh" "$spec" 2>&1 || true)
    line=$(printf '%s\n' "$res" | grep '^assertions:')
    case "$line" in
    *"| 1 failed as expected"*) printf '   ok  %s\n       %s\n' "$c" "$line" ;;
    *)
        echo "FAIL: $c: $line" >&2
        exit 1
        ;;
    esac
done < "$out/tagged.txt"
if [ "$tagged" -eq 0 ]; then
    echo "   none (expected: no case carries [!shouldfail] since T4.3)"
fi

echo
total=$("$out/urh" --list-tests --verbosity quiet | grep -c 'upload reorder\|detector' || true)
echo "== cases: $total listed, of which with [!shouldfail]: $tagged"
echo "upload-reorder-harness: all runs passed"
