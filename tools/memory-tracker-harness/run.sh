#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud run of the MemoryTracker cases of src/tests/video_core/memory_tracker.cpp against the real
# memory_tracker_base.h and word_manager.h (only the device page size is stubbed). The DeviceMemoryManager case
# needs the whole core library and runs only in tests.exe on Windows. Needs Catch2 3 and Python 3.
#
# Usage: sh tools/memory-tracker-harness/run.sh
# Env:   MEMORY_TRACKER_OUT  build directory (default ${TMPDIR:-/tmp}/memory-tracker-harness)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${MEMORY_TRACKER_OUT:-"${TMPDIR:-/tmp}/memory-tracker-harness"}
CXX=${CXX:-g++}
mkdir -p "$out"
rm -f "$out/mt" "$out/mt-asan" "$out/mt-tsan"
python3 "$here/extract.py" "$out/tracker_cases.cpp"
common="-std=c++20 -Wall -Wextra -I $here/stub -I $here/../../src"
$CXX $common -O2 "$out/tracker_cases.cpp" -pthread -lCatch2Main -lCatch2 -o "$out/mt"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -pthread "$out/tracker_cases.cpp" -lCatch2Main -lCatch2 -o "$out/mt-asan"
# docs/draw-path-plan.md 11: the reader thread and the writer thread of the held-write mirror, only that case.
$CXX $common -O1 -g -fsanitize=thread "$out/tracker_cases.cpp" -pthread -lCatch2Main -lCatch2 -o "$out/mt-tsan"
echo "== run: -O2"
"$out/mt"
echo "== run: ASan+UBSan"
"$out/mt-asan"
echo "== run: TSan, the mirror's reader and writer threads"
"$out/mt-tsan" '[held-mirror-tsan]'
