#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Mutation check for inventory 7.7.5: mutates a COPY of src/video_core/staging_invalidate.h (the copy
# precedes src/ on the include path; the source is never touched), builds the [invalidate] cases of
# src/tests/video_core/staging_invalidate.cpp against it and requires each mutant to fail at least one
# case through a normal assertion. A build failure, a signal (return code >= 128) or no failing case is an
# error of this script, never a "kill". The control (no mutation) must fail nothing.
# Needs Catch2 3 and python3.
#
# Usage: sh tools/frame-stats-harness/staging-invalidate-mutants.sh
# Env:   STAGING_MUTANTS_OUT  scratch directory (default ${TMPDIR:-/tmp}/staging-invalidate-mutants)
set -e
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
out=${STAGING_MUTANTS_OUT:-"${TMPDIR:-/tmp}/staging-invalidate-mutants"}
CXX=${CXX:-g++}
header="$root/src/video_core/staging_invalidate.h"
rm -rf "$out"
mkdir -p "$out"

run_one() {
    name=$1
    dir="$out/$name"
    mkdir -p "$dir/video_core"
    if [ "$name" = control ]; then
        cp "$header" "$dir/video_core/staging_invalidate.h"
    else
        python3 "$here/staging-invalidate-mutate.py" "$name" "$header" "$dir/video_core/staging_invalidate.h"
    fi
    $CXX -std=c++20 -Wall -Wextra -Werror -pthread -O1 -I "$dir" -I "$root/src" \
        "$root/src/tests/video_core/staging_invalidate.cpp" -lCatch2Main -lCatch2 -o "$dir/si" > "$dir/build.log" 2>&1 || {
        echo "ERROR: $name did not compile"; cat "$dir/build.log"; exit 2; }
    rc=0
    "$dir/si" "[invalidate]" > "$dir/run.log" 2>&1 || rc=$?
    failed=$(sed -n 's/^test cases: *[0-9]* | *[0-9]* passed | *\([0-9]*\) failed.*/\1/p' "$dir/run.log")
    if [ "$name" = control ]; then
        [ "$rc" -eq 0 ] || { echo "ERROR: control failed (rc=$rc)"; cat "$dir/run.log"; exit 2; }
        echo "== control: 0 cases failed"
        return
    fi
    if [ "$rc" -ge 128 ]; then echo "ERROR: $name ended by a signal (rc=$rc)"; exit 2; fi
    if [ "$rc" -eq 0 ] || [ -z "$failed" ]; then echo "SURVIVED: $name"; exit 1; fi
    echo "== $name: killed by $failed case(s)"
    grep -B1 -A0 "^staging invalidate:" "$dir/run.log" | grep "^staging invalidate:" | sed 's/^/   FAIL  /' | sort -u
}

run_one control
for m in search-pool ignore-absolute-offset no-clamp-to-object no-atom-rounding whole-block-size absent-as-coherent ignore-vkresult; do
    run_one "$m"
done
echo "staging-invalidate mutants: all killed"
