#!/bin/sh -e

# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds src/tests/video_core/clear_cover.cpp and discarded_ranges.cpp (the same Catch2 files the emulator's test target
# builds) against the REAL src/video_core/texture_cache/clear_cover.h and discarded_ranges.h, optimised and with
# AddressSanitizer + UndefinedBehaviorSanitizer, and runs each build in the declared order and in random order with the
# seeds 11 and 12 (docs/gpu-contract-inventory.md 7.10.8, D4; 7.10.11, step 1; 7.10.18, step 2). The headers are pure:
# there is no stand-in. It does NOT cover the wiring in the texture cache, in the rasterizers and in the readers that
# query the published ranges. Needs Catch2 3. Also alias_cover.cpp against alias_cover.h (D1 of
# docs/ocarina-walk-design.md 9.2) and its upload decision (P-2a, same doc, 39 and 41.2), which does not cover the
# wiring in JoinImages (the inputs it builds, the skip itself) either. And superseded_target.cpp against
# superseded_target.h (the decision of the superseded target sweep, docs/gpu-contract-inventory.md 7.10.37), which does
# not cover the sweep in TickFrame (the cursor, the facts it reads, the record, the deletion); and collector_budget.cpp
# against collector_budget.h (the budget of a pass of the collector), which does not cover RunGarbageCollector.
#
# Usage: tools/clear-cover-harness/run.sh
# Env:   CLEAR_COVER_OUT build directory; CLEAR_COVER_JOBS parallel compiler jobs (default: all processors)

set -e

here=$(cd "$(dirname "$0")" && pwd)
out=${CLEAR_COVER_OUT:-"${TMPDIR:-/tmp}/clear-cover-harness"}
mkdir -p "$out"

CXX=${CXX:-g++}
src="$here/../../src/tests/video_core/cbuf_array_read.cpp $here/../../src/tests/video_core/clear_cover.cpp $here/../../src/tests/video_core/discarded_ranges.cpp $here/../../src/tests/video_core/alias_cover.cpp $here/../../src/tests/video_core/superseded_target.cpp $here/../../src/tests/video_core/collector_budget.cpp $here/../../src/tests/video_core/video_memory_census.cpp $here/../../src/tests/video_core/forced_wait_slice.cpp"
common="-std=c++20 -Wall -Wextra -Werror -I $here/../../src"
libs="-lCatch2Main -lCatch2"

# One object per source, built in parallel and only when the source or a header it includes changed (the compiler
# writes the dependency list next to each object). CLEAR_COVER_JOBS: parallel jobs (default: all processors).
jobs=${CLEAR_COVER_JOBS:-$(nproc 2>/dev/null || echo 2)}

build() {
    name=$1
    shift
    obj="$out/obj-$name"
    mkdir -p "$obj"
    {
        printf 'CXX := %s\nFLAGS := %s %s\nLIBS := %s\nBIN := %s\n' "$CXX" "$common" "$*" "$libs" "$out/$name"
        printf 'OBJS :=\n'
        for file in $src; do
            # The directory is part of the object name: two test files may share a base name.
            stem=$(basename "$(dirname "$file")")-$(basename "$file" .cpp)
            printf 'OBJS += %s/%s.o\n%s/%s.o: %s\n\t$(CXX) $(FLAGS) -MMD -MP -c $< -o $@\n' "$obj" "$stem" "$obj" "$stem" "$file"
        done
        printf '$(BIN): $(OBJS)\n\t$(CXX) $(FLAGS) $(OBJS) $(LIBS) -o $@\n-include $(OBJS:.o=.d)\n'
    } > "$obj/Makefile.new"
    # A changed flag set or file list rebuilds everything: the objects depend on the makefile's text.
    if ! cmp -s "$obj/Makefile.new" "$obj/Makefile"; then
        rm -f "$obj"/*.o
        mv "$obj/Makefile.new" "$obj/Makefile"
    fi
    make -s -j "$jobs" -f "$obj/Makefile" "$out/$name"
}

rm -f "$out/cch" "$out/cch-asan"
echo "== build: -O2"
build cch -O2
echo "== build: -fsanitize=address,undefined"
build cch-asan -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all

for bin in cch cch-asan; do
    echo
    echo "== run: $bin, declared order"
    "$out/$bin"
    for seed in 11 12; do
        echo
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" --order rand --rng-seed "$seed"
    done
done

echo
total=$("$out/cch" --list-tests --verbosity quiet | grep -c 'clear cover\|range inside\|discard cover\|discarded set\|published ranges\|alias cover\|superseded target\|collector budget\|VM-0\|forced wait slice' || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
echo "clear-cover-harness: all runs passed"
