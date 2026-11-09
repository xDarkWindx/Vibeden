#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Full SPIR-V backend + real Sirit; IR objects come from ir_suite.sh. No emulator or driver is linked.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root="$here/../.."
ir=${NATIVE_IR_OUT:-/tmp/native-ir}
out=${NATIVE_HMMA_OUT:-/tmp/native-hmma}
: "${NATIVE_HMMA_SIRIT:?set NATIVE_HMMA_SIRIT to Sirit v1.0.5 source}"
mkdir -p "$out/obj"
python3 - "$root" "$NATIVE_HMMA_SIRIT" "$ir" "$out" <<'PY'
from pathlib import Path
import sys
root,sirit,ir,out=[Path(x).resolve() for x in sys.argv[1:]]
sources=[sirit/'src/sirit.cpp',*sorted((sirit/'src/instructions').glob('*.cpp')),*sorted((root/'src/shader_recompiler/backend/spirv').glob('*.cpp'))]
flags=f'-std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I {ir}/fmtinc -I {ir}/spvinc -I {sirit}/include -I {sirit}/src -I {root}/src'
lines=['.DELETE_ON_ERROR:','all: '+' '.join(str(out/'obj'/f'{i}.o') for i in range(len(sources)))]
for i,src in enumerate(sources):
 obj=out/'obj'/f'{i}.o';dep=obj.with_suffix('.d')
 if obj.exists() and not dep.exists():obj.unlink()
 lines += [f'{obj}: {src}',f'\trm -f {obj}',f'\tg++ {flags} -MMD -MF {dep} -c {src} -o {obj}']
lines += [f'-include $(wildcard {out}/obj/*.d)']
(out/'objects.mk').write_text('\n'.join(lines)+'\n')
PY
make -s -j "$(nproc)" -f "$out/objects.mk"
[ "${NATIVE_HMMA_BUILD_ONLY:-0}" = 1 ] && exit 0
[ "${NATIVE_HMMA_SKIP_IR_BUILD:-0}" = 1 ] || NATIVE_IR_BUILD_ONLY=1 sh "$root/tools/native-shader-harness/ir_suite.sh"
rm -f "$out/hmma"
${CXX:-g++} -std=c++20 -O0 -g0 -w -DFMT_HEADER_ONLY -I "$ir/fmtinc" -I "$ir/spvinc" -I "$NATIVE_HMMA_SIRIT/include" -I "$root/src" \
 "$root/src/tests/video_core/native_hmma.cpp" "$here/measure.cpp" "$out"/obj/*.o "$ir"/obj/*.o -lCatch2Main -lCatch2 -Wl,--unresolved-symbols=ignore-all -o "$out/hmma"
NATIVE_HMMA_SPIRV_OUT="$out/modules" "$out/hmma" '[native-hmma],[native-hmma-size]'
if [ -n "${SPIRV_VAL:-}" ]; then
 for file in "$out"/modules/*.spv; do "$SPIRV_VAL" --target-env vulkan1.2 "$file"; done
fi
