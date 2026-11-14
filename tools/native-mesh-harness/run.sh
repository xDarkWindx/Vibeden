#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# B4 step 5 (docs/native-shader-gaps.md S15.44, closed in S15.48): the SPIR-V emission of task and mesh programs with
# the real backend and Sirit, read back from the serialized module (src/tests/video_core/native_mesh.cpp), every module
# through spirv-val --target-env vulkan1.3 when SPIRV_VAL is set, and the P6 check: the modules of programs that are not
# task or mesh are word for word the ones the base commit emits.
#
# Usage: NATIVE_MESH_SIRIT=/path/to/sirit-v1.0.5 [SPIRV_VAL=spirv-val] [NATIVE_MESH_BASE=<commit>] [NATIVE_MESH_BUILD_ONLY=1] sh tools/native-mesh-harness/run.sh
# The IR objects come from tools/native-shader-harness/ir_suite.sh (NATIVE_IR_OUT); the backend objects go to
# NATIVE_MESH_OUT (default ${TMPDIR:-/tmp}/native-mesh). Without NATIVE_MESH_BASE the P6 comparison is skipped, and
# says so. Needs g++, make, Catch2 3, Boost, git.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
. "$root/tools/native-shader-harness/build_identity.sh"
ir=${NATIVE_IR_OUT:-"${TMPDIR:-/tmp}/native-ir"}
out=${NATIVE_MESH_OUT:-"${TMPDIR:-/tmp}/native-mesh"}
: "${NATIVE_MESH_SIRIT:?set NATIVE_MESH_SIRIT to the Sirit v1.0.5 source}"
mkdir -p "$out"

# Backend objects of one source tree into one directory (header dependencies tracked, failures stop the build).
backend() { # <src root> <object dir>
    mkdir -p "$2"
    python3 -I - "$1" "$NATIVE_MESH_SIRIT" "$ir" "$2" "$headers/include" <<'PY'
from pathlib import Path
import sys
root, sirit, ir, out, headers = [Path(x).resolve() for x in sys.argv[1:]]
sources = [sirit / 'src/sirit.cpp', *sorted((sirit / 'src/instructions').glob('*.cpp')),
           *sorted((root / 'src/shader_recompiler/backend/spirv').glob('*.cpp'))]
flags = f'-std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I {ir}/fmtinc -I {headers} -I {ir}/spvinc -I {sirit}/include -I {sirit}/src -I {root}/src'
# The identity of this build (build_identity.sh): resolved root, the compile command (it carries the Sirit folder) and the sources.
(out / 'build-identity.candidate').write_text(f'root: {root}\ncxx: g++ {flags}\nsources:\n' + ''.join(f'{x}\n' for x in sources))
lines = ['.DELETE_ON_ERROR:', 'all: ' + ' '.join(str(out / f'{i}.o') for i in range(len(sources)))]
for i, src in enumerate(sources):
    obj = out / f'{i}.o'
    dep = obj.with_suffix('.d')
    if obj.exists() and not dep.exists():
        obj.unlink()
    lines += [f'{obj}: {src}', f'\trm -f {obj}', f'\tg++ {flags} -MMD -MF {dep} -c {src} -o {obj}']
lines += [f'-include $(wildcard {out}/*.d)']
(out / 'objects.mk').write_text('\n'.join(lines) + '\n')
PY
    build_identity_sync "$2" "$2/build-identity.candidate"
    make -s -j "$(nproc)" -f "$2/objects.mk"
}

NATIVE_IR_BUILD_ONLY=1 NATIVE_IR_OUT="$ir" sh "$root/tools/native-shader-harness/ir_suite.sh"
# Sirit includes more SPIR-V headers than the IR suite fetches (spirv.hpp, the extended instruction sets).
headers="$out/SPIRV-Headers"
if [ ! -f "$headers/include/spirv/unified1/spirv.hpp" ]; then
    rm -rf "$headers"
    git clone -q --depth 1 https://github.com/KhronosGroup/SPIRV-Headers.git "$headers"
fi
backend "$root" "$out/obj"
# NATIVE_MESH_BUILD_ONLY=1 stops here: the backend objects for ir_suite.sh NATIVE_IR_BACKEND_OBJ (the fingerprint of
# tools/native-shader-harness/fingerprint.sh), without the mesh cases.
[ "${NATIVE_MESH_BUILD_ONLY:-0}" = 1 ] && exit 0
cxx="g++ -std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I $ir/fmtinc -I $headers/include -I $ir/spvinc -I $NATIVE_MESH_SIRIT/include"
rm -f "$out/mesh"
$cxx -I "$root/src" "$root/src/tests/video_core/native_mesh.cpp" "$out"/obj/*.o "$ir"/obj/*.o -lCatch2Main -lCatch2 -pthread \
    -Wl,--unresolved-symbols=ignore-all -o "$out/mesh"
rm -rf "$out/modules"
NATIVE_MESH_SPIRV_OUT="$out/modules" "$out/mesh" '[native-mesh-spirv],[native-spirv-emit]'
if [ -n "${SPIRV_VAL:-}" ]; then
    n=0
    for file in "$out"/modules/*.spv; do "$SPIRV_VAL" --target-env vulkan1.3 --scalar-block-layout "$file"; n=$((n + 1)); done
    echo "spirv-val (vulkan1.3, scalar block layout as the backend uses it): $n modules valid"
else
    echo "spirv-val: not run (SPIRV_VAL unset)"
fi

# P6: vertex, geometry and fragment modules without a mesh program, against the base commit's backend.
if [ -z "${NATIVE_MESH_BASE:-}" ]; then
    echo "P6 words: not run (NATIVE_MESH_BASE unset)"
    exit 0
fi
# The base tree gets its own frontend objects too: IR::Program changed layout in step 5.
base="$out/base-tree"
# The base objects are kept between runs (incremental), but the extracted tree's sources get the base commit's date, older
# than the objects, and the ir_suite.sh of an old base may not know the build identity (R1-D1, architecture-plan.md 12.11):
# another NATIVE_MESH_BASE in the same output directory would hand out the objects of the previous base. So the resolved
# commit is stored; when it differs or is missing and base objects exist, they are deleted before building.
basecommit=$(git -C "$root" rev-parse "$NATIVE_MESH_BASE^{commit}")
if [ -d "$out/base-ir/obj" ] || [ -d "$out/base-obj" ]; then
    stored=$(cat "$out/base-commit.txt" 2> /dev/null || true)
    if [ "$stored" != "$basecommit" ]; then
        echo "P6 base objects dropped: base commit is $basecommit, stored ${stored:-none}" >&2
        rm -rf "$out/base-ir/obj" "$out/base-obj"
    fi
fi
printf '%s\n' "$basecommit" > "$out/base-commit.txt"
rm -rf "$base"
mkdir -p "$base" "$out/base-ir/fmtinc" "$out/base-ir/spvinc"
git -C "$root" archive "$NATIVE_MESH_BASE" src tools/native-shader-harness | tar -x -C "$base"
cp -r "$ir/fmtinc/." "$out/base-ir/fmtinc/"
cp -r "$ir/spvinc/." "$out/base-ir/spvinc/"
NATIVE_IR_BUILD_ONLY=1 NATIVE_IR_OUT="$out/base-ir" sh "$base/tools/native-shader-harness/ir_suite.sh"
backend "$base" "$out/base-obj"
for tree in current base; do
    if [ "$tree" = current ]; then src="$root/src"; objs="$out/obj"; irobjs="$ir/obj"
    else src="$base/src"; objs="$out/base-obj"; irobjs="$out/base-ir/obj"; fi
    rm -f "$out/p6-$tree"
    $cxx -I "$src" "$here/p6_words.cpp" "$objs"/*.o "$irobjs"/*.o -pthread -Wl,--unresolved-symbols=ignore-all \
        -o "$out/p6-$tree"
    "$out/p6-$tree" > "$out/p6-$tree.txt"
done
cat "$out/p6-current.txt"
if cmp -s "$out/p6-current.txt" "$out/p6-base.txt"; then
    echo "P6 words: identical to $NATIVE_MESH_BASE"
else
    echo "P6 words: DIFFERENT from $NATIVE_MESH_BASE" >&2
    diff "$out/p6-base.txt" "$out/p6-current.txt" >&2 || true
    exit 1
fi
