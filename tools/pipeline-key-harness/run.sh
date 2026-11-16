#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# docs/draw-path-plan.md 18.2 item 1: builds src/tests/video_core/pipeline_key_registers.cpp against the REAL
# src/video_core/renderer_vulkan/pipeline_key_registers.h (and so the real Maxwell3D::Regs layout), -O2 and ASan+UBSan.
# maxwell_3d.h needs fmt 10 (fetched once, as back-stats-harness does) and is not warning-clean on GCC (-w).
# Needs g++, Catch2 3 and curl. Usage: sh tools/pipeline-key-harness/run.sh   Env: PIPELINE_KEY_OUT (build directory)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${PIPELINE_KEY_OUT:-"${TMPDIR:-/tmp}/pipeline-key-harness"}
mkdir -p "${out:?}/fmtinc/fmt"
if [ ! -f "$out/fmtinc/fmt/format.h" ]; then
    for f in args.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h std.h xchar.h; do
        curl -sS -f -m 60 -o "$out/fmtinc/fmt/$f" "https://raw.githubusercontent.com/fmtlib/fmt/10.2.1/include/fmt/$f"
    done
fi
CXX=${CXX:-g++}
common="-std=c++20 -w -pthread -DFMT_HEADER_ONLY -I $out/fmtinc -I $root/tools/list-diag-harness/stub -I $root/src"
src="$root/src/tests/video_core/pipeline_key_registers.cpp"
rm -f -- "${out:?}/pkh" "${out:?}/pkh-asan"
echo "== build: -O2"
$CXX $common -O2 "$src" -lCatch2Main -lCatch2 -o "$out/pkh"
echo "== build: -fsanitize=address,undefined"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all "$src" -lCatch2Main -lCatch2 -o "$out/pkh-asan"
for bin in pkh pkh-asan; do
    echo "== run: $bin"
    "$out/$bin" '[pipeline-key]'
done
total=$("$out/pkh" '[pipeline-key]' --list-tests --verbosity quiet | grep -c 'pipeline key registers' || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }
echo "pipeline-key-harness: all runs passed"
