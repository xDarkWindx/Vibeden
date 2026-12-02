#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud run of the MemoryTracker cases of src/tests/video_core/memory_tracker.cpp against the real
# memory_tracker_base.h and word_manager.h (only the device page size is stubbed; the logger drops its messages,
# log_stub.cpp). The DeviceMemoryManager case needs the whole core library and runs only in tests.exe on Windows. Needs
# Catch2 3, Python 3 and curl (the fmt 10 headers, fetched once: common/logging.h needs fmt 10).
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
mkdir -p "$out/fmtinc/fmt"
if [ ! -f "$out/fmtinc/fmt/format.h" ]; then
    for f in args.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h std.h xchar.h; do
        curl -sS -f -m 60 -o "$out/fmtinc/fmt/$f" "https://raw.githubusercontent.com/fmtlib/fmt/10.2.1/include/fmt/$f"
    done
fi
common="-std=c++20 -Wall -Wextra -DFMT_HEADER_ONLY -isystem $out/fmtinc -I $here/stub -I $here/../../src"
sources="$out/tracker_cases.cpp $here/log_stub.cpp"
$CXX $common -O2 $sources -pthread -lCatch2Main -lCatch2 -o "$out/mt"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -pthread $sources -lCatch2Main -lCatch2 -o "$out/mt-asan"
# docs/draw-path-plan.md 11: the reader thread and the writer thread of the held-write mirror, only that case.
$CXX $common -O1 -g -fsanitize=thread $sources -pthread -lCatch2Main -lCatch2 -o "$out/mt-tsan"
echo "== run: -O2"
"$out/mt"
echo "== run: ASan+UBSan"
"$out/mt-asan"
echo "== run: TSan, the mirror's reader and writer threads"
"$out/mt-tsan" '[held-mirror-tsan]'
