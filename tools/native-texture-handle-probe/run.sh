#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# Usage: sh tools/native-texture-handle-probe/run.sh [dump dir with *_fs.ash / *_vs.ash]
# Default dump: the one S13 uses, unzipped to a scratch folder. Env: DEPTH=<n> (shape depth, default 6), FILTER=<text>
# (only files whose name has it). Needs the IR objects of the native-shader-harness (built here when missing).
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root="$here/../.."
ir=${NATIVE_IR_OUT:-${TMPDIR:-/tmp}/native-ir}
out=${TEXTURE_PROBE_OUT:-${TMPDIR:-/tmp}/native-texture-probe}
mkdir -p "$out"
dump=${1:-}
if [ -z "$dump" ]; then
    dump="$out/dump"
    if [ ! -d "$dump" ]; then
        # The one archive of dumps; the arrival of 2026-11-10 is the corpus the counts of S13 and S15 were made on.
        python3 -I "$root/tools/dumps/shader_zip.py" extract "$dump" --origin "${DUMP_ORIGIN:-2026-11-10-ocarina-cena3d}" >/dev/null
    fi
fi
NATIVE_IR_OUT="$ir" NATIVE_IR_BUILD_ONLY=1 sh "$root/tools/native-shader-harness/ir_suite.sh" >/dev/null
python3 "$here/make_translate_copy.py" "$root/src/shader_recompiler/frontend/maxwell/translate_program.cpp" "$out/translate_copy.cpp"
g++ -std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I "$ir/fmtinc" -I "$ir/spvinc" -I "$root/src" \
    "$here/probe.cpp" "$out/translate_copy.cpp" "$here/stubs.cpp" "$ir"/obj/*.o -o "$out/probe"
"$out/probe" "$dump"
