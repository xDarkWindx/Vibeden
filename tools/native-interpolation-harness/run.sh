#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Real GetAttribute SPIR-V emission, including the builtins FragCoord and PointCoord, with the vendored Sirit API.
# Like native-shader-harness/ir_suite.sh, this omits the emulator/logger: reaching an omitted symbol fails the process.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root="$here/../.."
ir=${NATIVE_IR_OUT:-/tmp/native-ir}
out=${NATIVE_INTERPOLATION_OUT:-/tmp/native-interpolation}
: "${NATIVE_IPA_SIRIT:?set NATIVE_IPA_SIRIT to the Sirit v1.0.5 source tree}"
mkdir -p "$out/obj"
NATIVE_IR_BUILD_ONLY=1 sh "$root/tools/native-shader-harness/ir_suite.sh"
python3 - "$root" "$NATIVE_IPA_SIRIT" "$ir" "$out" <<'PY'
from pathlib import Path
import sys
root,sirit,ir,out=map(lambda x:Path(x).resolve(),sys.argv[1:])
sources=[sirit/'src/sirit.cpp',*sorted((sirit/'src/instructions').glob('*.cpp'))]
sources += [root/'src/shader_recompiler/backend/spirv'/n for n in ['spirv_emit_context.cpp','emit_spirv_context_get_set.cpp']]
sources += [root/'src/shader_recompiler/backend/glsl'/n for n in ['glsl_emit_context.cpp','emit_glsl_context_get_set.cpp','var_alloc.cpp']]
flags=f'-std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I {ir}/fmtinc -I {ir}/spvinc -I {sirit}/include -I {sirit}/src -I {root}/src'
lines=['.DELETE_ON_ERROR:','all: '+' '.join(str(out/'obj'/f'{i}.o') for i in range(len(sources)))]
for i,src in enumerate(sources):
 obj=out/'obj'/f'{i}.o';dep=obj.with_suffix('.d')
 if obj.exists() and not dep.exists(): obj.unlink()
 lines += [f'{obj}: {src}',f'\trm -f {obj}',f'\tg++ {flags} -MMD -MF {dep} -c {src} -o {obj}']
lines+= [f'-include $(wildcard {out}/obj/*.d)']
(out/'objects.mk').write_text('\n'.join(lines)+'\n')
PY
make -s -j "$(nproc)" -f "$out/objects.mk"
[ "${NATIVE_INTERPOLATION_BUILD_ONLY:-0}" = 1 ] && exit 0
rm -f "$out/ipa"
${CXX:-g++} -std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I "$ir/fmtinc" -I "$ir/spvinc" \
    -I "$NATIVE_IPA_SIRIT/include" -I "$root/src" "$root/src/tests/video_core/native_interpolation.cpp" \
    "$out"/obj/*.o "$ir"/obj/*.o -lCatch2Main -lCatch2 -Wl,--unresolved-symbols=ignore-all -o "$out/ipa"
NATIVE_IPA_SPIRV_OUT="$out/modules" "$out/ipa" '[native-interpolation]'
if [ -n "${SPIRV_VAL:-}" ]; then
    for file in "$out"/modules/*.spv; do "$SPIRV_VAL" --target-env vulkan1.0 "$file"; done
    echo "native interpolation: $(ls "$out"/modules/*.spv | wc -l) real backend modules validated for Vulkan 1.0"
else
    echo 'native interpolation: SPIRV_VAL unset; external validation not run'
fi
