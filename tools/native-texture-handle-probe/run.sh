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
    # The one archive of dumps; the newest Ocarina arrival by default. The counts of S13 and S15 were made on the
    # arrival of 2026-11-10, whose Ocarina programs left the archive on 2026-11-15 (50 MiB ceiling): extract it from an
    # earlier commit's docs/dumps/shaders.zip (git show <commit>:docs/dumps/shaders.zip) to reproduce them. The
    # folder is named after the arrival and the archive's hash, so another arrival or a changed archive is never read
    # from an older extraction (docs/dumps/README.md, Dump-D1).
    origin=${DUMP_ORIGIN:-2026-11-14-ocarina-6423987}
    stamp=$(sha256sum "$root/docs/dumps/shaders.zip" | cut -c1-12)
    dump="$out/dump-$origin-$stamp"
    if [ ! -d "$dump" ]; then
        python3 -I "$root/tools/dumps/shader_zip.py" extract "$dump" --origin "$origin" >/dev/null
    fi
    echo "corpus: arrival $origin of docs/dumps/shaders.zip ($stamp), $(ls "$dump" | wc -l) files, in $dump"
fi
NATIVE_IR_OUT="$ir" NATIVE_IR_BUILD_ONLY=1 sh "$root/tools/native-shader-harness/ir_suite.sh" >/dev/null
python3 "$here/make_translate_copy.py" "$root/src/shader_recompiler/frontend/maxwell/translate_program.cpp" "$out/translate_copy.cpp"
g++ -std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I "$ir/fmtinc" -I "$ir/spvinc" -I "$root/src" \
    "$here/probe.cpp" "$out/translate_copy.cpp" "$here/stubs.cpp" "$ir"/obj/*.o -o "$out/probe"
"$out/probe" "$dump"
