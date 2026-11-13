#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Differential translation of dumped programs (docs/native-shader-gaps.md S15.71 test 2 and S15.73): builds the
# shader_recompiler frontend and IR passes of this tree and of a reference fork's tree, runs the SAME dumped programs
# (<title>_<hash>_<stage>.ash with its .env) through both, and groups where the IR differs (compare.py). It answers
# "where does our translation of a program differ from the reference's", not "which one is right": a difference is
# read on both sides before it is called a value difference, and the SPIR-V backend and the emulator are not part of
# it. The .ash is our lowering's output (Maxwell words plus the address map), so a difference in the Ampere lowering
# does not show here (tools/native-lowering-diff compares acceptance of the lowering).
#
# Usage: sh tools/native-ir-diff/run.sh <dump dir> <reference src dir> [grep -E pattern over file names]
#   The dump dir comes from python3 -I tools/dumps/shader_zip.py extract <dir>; the reference is a checkout's src/
#   (shader_recompiler/, common/ and video_core/ are enough, a sparse checkout works). Programs without a .env, or
#   whose .env has no stage (before S15.60), are listed as failures. Default pattern: every vs, fs, gs, cs program.
# Env: NATIVE_IR_DIFF_OUT  work directory (default ${TMPDIR:-/tmp}/native-ir-diff); objects are kept with header
#      dependencies, so a second run rebuilds only what changed.
# Needs g++ (C++20), make, Python 3, curl (fmt 10.2.1 and SPIRV-Headers, fetched once), ~4 minutes the first time.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
dump=$1
ref=$(cd "$2" && pwd)
pattern=${3:-'_(vs|fs|gs|cs)\.ash$'}
out=${NATIVE_IR_DIFF_OUT:-"${TMPDIR:-/tmp}/native-ir-diff"}
[ -d "$ref/shader_recompiler" ] && [ -d "$ref/common" ] || { echo "$ref has no shader_recompiler/ and common/" >&2; exit 2; }
mkdir -p "$out/fmtinc/fmt" "$out/spvinc/spirv/unified1" "$out/inc/video_core"
if [ ! -f "$out/fmtinc/fmt/format.h" ]; then
    for f in args.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h std.h xchar.h; do
        curl -sS -f -m 60 -o "$out/fmtinc/fmt/$f" "https://raw.githubusercontent.com/fmtlib/fmt/10.2.1/include/fmt/$f"
    done
fi
if [ ! -f "$out/spvinc/spirv/unified1/spirv.hpp11" ]; then
    for f in spirv.hpp11 spirv.h; do
        curl -sS -f -m 60 -o "$out/spvinc/spirv/unified1/$f" "https://raw.githubusercontent.com/KhronosGroup/SPIRV-Headers/main/include/spirv/unified1/$f"
    done
fi
# The dump environment parser is ours and header-only; the reference tree does not have it.
cp "$root/src/video_core/shader_dump_env.h" "$out/inc/video_core/"

build() { # <src root> <object dir> <extra flags>
    src=$1; obj=$2; extra=$3
    mkdir -p "$obj/o"
    flags="-std=c++20 -O1 -g0 -w -DFMT_HEADER_ONLY $extra -I $out/fmtinc -I $out/spvinc -I $src -I $out/inc"
    list="$obj/sources.txt"
    (cd "$src" && find shader_recompiler/frontend shader_recompiler/ir_opt -name '*.cpp'; find shader_recompiler -maxdepth 1 -name '*.cpp'
     for f in common/assert.cpp common/cityhash.cpp common/settings.cpp common/settings_common.cpp; do echo "$f"; done) | sort -u > "$list"
    {
        echo ".DELETE_ON_ERROR:"
        printf 'all:'
        while read -r s; do printf ' %s/o/%s.o' "$obj" "$(echo "$s" | tr / _)"; done < "$list"
        printf '\n'
        while read -r s; do
            o="$obj/o/$(echo "$s" | tr / _).o"
            printf '%s: %s/%s\n\trm -f %s\n\tg++ %s -MMD -MF %s.d -c %s/%s -o %s\n' "$o" "$src" "$s" "$o" "$flags" "$o" "$src" "$s" "$o"
        done < "$list"
        printf -- '-include $(wildcard %s/o/*.d)\n' "$obj"
    } > "$obj/objects.mk"
    objects=$(while read -r s; do echo "$obj/o/$(echo "$s" | tr / _).o"; done < "$list")
    # Only the objects of the list are linked; one without its dependency file was not built by this script.
    for o in "$obj"/o/*.o; do
        [ -e "$o" ] || continue
        if ! echo "$objects" | grep -qxF "$o" || [ ! -e "$o.d" ]; then rm -f "$o" "$o.d"; fi
    done
    make -s -f "$obj/objects.mk" -j "$(nproc)"
    g++ $flags -c "$here/log_stub.cpp" -o "$obj/log_stub.o"
    g++ $flags -c "$here/drv.cpp" -o "$obj/drv.o"
    # Unresolved symbols (the video_core environments, the SPIR-V backend) are ignored: reaching one crashes visibly.
    g++ -o "$obj/drv" "$obj/drv.o" "$obj/log_stub.o" $objects -pthread -Wl,--unresolved-symbols=ignore-all 2> "$obj/link.log" ||
        { cat "$obj/link.log"; exit 1; }
}
build "$root/src" "$out/ours" ""
build "$ref" "$out/ref" "-DREF"

programs=$(ls "$dump" | grep -E "$pattern" | sed "s|^|$dump/|")
[ -n "$programs" ] || { echo "no program in $dump matches $pattern" >&2; exit 2; }
rm -rf "$out/ours/ir" "$out/ref/ir" "$out/work"
# shellcheck disable=SC2086
"$out/ours/drv" "$out/ours/ir" $programs > "$out/ours/result.txt" 2> "$out/ours/log.txt"
# shellcheck disable=SC2086
"$out/ref/drv" "$out/ref/ir" $programs > "$out/ref/result.txt" 2> "$out/ref/log.txt"
echo "programs: $(echo "$programs" | wc -l); ours translate $(grep -c ' OK$' "$out/ours/result.txt" || true), the reference $(grep -c ' OK$' "$out/ref/result.txt" || true)"
echo "== failures (ours, then the reference), by reason"
grep -h ' FAIL ' "$out/ours/result.txt" | cut -d' ' -f3- | cut -c1-120 | sort | uniq -c | sort -rn | sed 's/^/ours /'
grep -h ' FAIL ' "$out/ref/result.txt" | cut -d' ' -f3- | cut -c1-120 | sort | uniq -c | sort -rn | sed 's/^/ref  /'
echo "== translation warnings: ours $(wc -l < "$out/ours/log.txt"), the reference $(wc -l < "$out/ref/log.txt") (in */log.txt)"
python3 -I "$here/compare.py" "$out/ours/ir" "$out/ref/ir" "$out/work"
