#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud build of src/tests/video_core/native_shader.cpp (the WHOLE file) against the real shader_recompiler
# frontend (IR, Maxwell translation, Flow CFG, Ampere lowering), so the native-shader cases that need the IR run
# here and not only in tests.exe. The SPIR-V backend, the video_core environments, Settings and the logger are
# not built: the link ignores unresolved symbols, so a case that reaches one of them crashes (a SIGSEGV is visible),
# it does not pass by accident. Run only the cases you need; ignore the rest of the file.
#
# Needs g++, Catch2 3, curl (for the fmt 10 and SPIRV-Headers headers, fetched once) and ~3 minutes the first time.
# Usage: sh tools/native-shader-harness/ir_suite.sh '<Catch2 test spec>'      (default: the S1/G2 cases)
# Env:   NATIVE_IR_OUT  work directory (default ${TMPDIR:-/tmp}/native-ir)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
out=${NATIVE_IR_OUT:-"${TMPDIR:-/tmp}/native-ir"}
spec=${1:-"Native full warp*,Native scalar attribute*,Native predicated loop*,Native unsigned global*,Native mip count*,Native global reduction*"}
mkdir -p "$out/fmtinc/fmt" "$out/spvinc/spirv/unified1" "$out/obj"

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

flags="-std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I $out/fmtinc -I $out/spvinc -I $root/src"
list="$out/sources.txt"
(cd "$root" && find src/shader_recompiler/frontend src/shader_recompiler/ir_opt -name '*.cpp'; find src/shader_recompiler -maxdepth 1 -name '*.cpp'; echo src/common/assert.cpp) | sort -u > "$list"
# Objects are keyed by source path; a source newer than its object is rebuilt.
cat "$list" | (cd "$root" && xargs -P "$(nproc)" -I{} sh -c '
    o="'"$out"'/obj/$(echo {} | tr / _).o"
    if [ ! -f "$o" ] || [ {} -nt "$o" ]; then g++ '"$flags"' -c {} -o "$o" || echo "FAILED {}"; fi')
rm -f "$out/native_shader.o" "$out/native_ir"
g++ $flags -c "$root/src/tests/video_core/native_shader.cpp" -o "$out/native_shader.o"
g++ -o "$out/native_ir" "$out/native_shader.o" "$out"/obj/*.o -lCatch2Main -lCatch2 -pthread -Wl,--unresolved-symbols=ignore-all 2>/dev/null
"$out/native_ir" "$spec"
