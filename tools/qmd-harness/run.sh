#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Native QMD scheduler cases (src/tests/video_core/native_semaphore.cpp, tag [native-gpu]) over the pure header
# src/video_core/native_qmd.h: -O2 and ASan+UBSan, each in declared order and in random order with seeds 11 and 12.
# A failing case is reported and the script exits non-zero after the other builds ran; nothing is skipped or tagged away.
# Needs Catch2 3. Usage: sh tools/qmd-harness/run.sh
set -u
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${QMD_HARNESS_OUT:-${TMPDIR:-/tmp}/qmd-harness}
mkdir -p "$out"
status=0
for mode in o2 asan; do
    case "$mode" in
        o2) flags='-O2';;
        asan) flags='-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all';;
    esac
    rm -f "$out/$mode"
    # shellcheck disable=SC2086
    if ! ${CXX:-g++} -std=c++20 -Wall -Wextra -Werror -pthread $flags -I "$root/src" \
        "$root/src/tests/video_core/native_semaphore.cpp" -lCatch2Main -lCatch2 -o "$out/$mode"; then
        echo "qmd-harness: $mode build failed" >&2
        exit 2
    fi
    for order in "" "--order rand --rng-seed 11" "--order rand --rng-seed 12"; do
        echo "== $mode ${order:-declared order}"
        # shellcheck disable=SC2086
        if "$out/$mode" '[native-gpu]' $order >"$out/$mode.log" 2>&1; then
            tail -n 2 "$out/$mode.log"
        else
            echo "qmd-harness: FAILED ($mode ${order:-declared order}); failing cases:" >&2
            grep -B3 -E '^\.{20,}$' "$out/$mode.log" | grep -vE '^(-|\.|--$)' | head -n 40 >&2
            tail -n 3 "$out/$mode.log" >&2
            status=1
        fi
    done
done
exit $status
