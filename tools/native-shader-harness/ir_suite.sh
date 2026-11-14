#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud build of src/tests/video_core/native_shader.cpp (the WHOLE file, or the one NATIVE_IR_TEST names) against the real shader_recompiler
# frontend (IR, Maxwell translation, Flow CFG, Ampere lowering), so the native-shader cases that need the IR run
# here and not only in tests.exe. Settings is the real common/settings.cpp (TranslateProgram and the SPIR-V backend
# read Settings::values; before it was linked, a case that reached TranslateProgram died with SIGSEGV). The SPIR-V
# backend is linked only with NATIVE_IR_BACKEND_OBJ (the object directory tools/native-mesh-harness/run.sh builds,
# with Sirit). The video_core environments are not built: the link ignores unresolved symbols, so a case that reaches
# them crashes (a SIGSEGV is visible), it does not pass by accident. The logger is log_stub.cpp, which drops the message (a pass may log on a path under test).
# Run only the cases you need; ignore the rest of the file.
#
# NATIVE_IR_BUILD_ONLY=1 builds just the objects (the mutants runner calls it first so it never links stale ones).
# Needs g++, make, Catch2 3, curl (for the fmt 10 and SPIRV-Headers headers, fetched once) and ~3 minutes the first time.
# Usage: sh tools/native-shader-harness/ir_suite.sh '<Catch2 test spec>'      (default: the S1/G2 cases)
# Env:   NATIVE_IR_OUT  work directory (default ${TMPDIR:-/tmp}/native-ir)
#        NATIVE_IR_TEST  test file of src/tests/video_core to build (default native_shader.cpp); the hidden case of
#                        dumped shaders, [.native-shader-captured], is native_shader_captured.cpp (Smell-D12)
#        NATIVE_IR_BACKEND_OBJ  SPIR-V backend and Sirit objects to link (for EDEN_NATIVE_SPIRV_CHECK)
#        NATIVE_IR_VIDEO_ENV=1  also builds and links src/video_core/shader_environment.cpp (the environments and the
#                        disk pipeline cache file: SerializePipeline, LoadPipelines, RewritePipelineFile), for the
#                        cases that serialize and read records ([pipeline-cache-file], docs/speed-round.md V7.2; the
#                        storage pointer round trip of native_shader.cpp). What it reaches beyond them (GPU memory, the
#                        engines, common/fs, the policies) is still not linked and crashes visibly.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd -P)
. "$here/build_identity.sh"
out=${NATIVE_IR_OUT:-"${TMPDIR:-/tmp}/native-ir"}
test=${NATIVE_IR_TEST:-native_shader.cpp}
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
(cd "$root" && find src/shader_recompiler/frontend src/shader_recompiler/ir_opt -name '*.cpp'; find src/shader_recompiler -maxdepth 1 -name '*.cpp'; echo src/common/assert.cpp; echo src/common/cityhash.cpp; echo src/common/settings.cpp; echo src/common/settings_common.cpp; echo tools/native-shader-harness/log_stub.cpp
    [ "${NATIVE_IR_VIDEO_ENV:-0}" = 1 ] && echo src/video_core/shader_environment.cpp || true) | sort -u > "$list"

# Objects come from a generated Makefile with header dependency tracking (-MMD): a changed header rebuilds every
# consumer, a failing compile fails this script (make stops, and .DELETE_ON_ERROR removes the half-written object), and
# an object whose source left the list (or has no dependency file) is deleted, and a recipe deletes its object before
# compiling, so a stale object can never reach the link.
# The objects of $out/obj belong to one build identity (tree root, compile command, source list): see build_identity.sh.
{ echo "root: $root"; echo "cxx: g++ $flags"; echo "sources:"; cat "$list"; } > "$out/obj/build-identity.candidate"
build_identity_sync "$out/obj" "$out/obj/build-identity.candidate"
mk="$out/objects.mk"
{
    echo ".DELETE_ON_ERROR:"
    printf 'OBJS ='
    while read -r src; do printf ' %s/obj/%s.o' "$out" "$(echo "$src" | tr / _)"; done < "$list"
    printf '\nall: $(OBJS)\n'
    while read -r src; do
        o="$out/obj/$(echo "$src" | tr / _).o"
        printf '%s: %s/%s\n\trm -f %s %s.d\n\tg++ %s -MMD -MF %s.d -c %s/%s -o %s\n' "$o" "$root" "$src" "$o" "$o" "$flags" "$o" "$root" "$src" "$o"
    done < "$list"
    printf -- '-include $(wildcard %s/obj/*.d)\n' "$out"
} > "$mk"
keep=$(while read -r src; do echo "$out/obj/$(echo "$src" | tr / _).o"; done < "$list")
for old in "$out"/obj/*.o; do
    [ -e "$old" ] || continue
    # An object that is not on the list, or that has no dependency file (built before tracking existed), cannot be trusted.
    if ! echo "$keep" | grep -qxF "$old" || [ ! -e "$old.d" ]; then rm -f "$old" "$old.d"; fi
done
make -s -f "$mk" -j "$(nproc)"
[ "${NATIVE_IR_BUILD_ONLY:-0}" = 1 ] && exit 0
rm -f "$out/native_shader.o" "$out/native_ir"
g++ $flags -c "$root/src/tests/video_core/$test" -o "$out/native_shader.o"
backend_objects=""
[ -n "${NATIVE_IR_BACKEND_OBJ:-}" ] && backend_objects=$(ls "$NATIVE_IR_BACKEND_OBJ"/*.o)
g++ -o "$out/native_ir" "$out/native_shader.o" "$out"/obj/*.o $backend_objects -lCatch2Main -lCatch2 -pthread -Wl,--unresolved-symbols=ignore-all 2> "$out/link.log" ||
    { cat "$out/link.log"; exit 1; }
"$out/native_ir" "$spec"
