#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Real objects, not stand-ins. Supply dependency headers through CPATH, libraries are not linked.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${QUERY_COMPILE_OUT:-/tmp/query-segments-compile}
mkdir -p "$out/include/video_core/host_shaders"
export CPATH="$out/include${CPATH:+:$CPATH}"
python3 - "$root" "$out" <<'PY'
from pathlib import Path
import os, re, subprocess, sys
root, out = map(Path, sys.argv[1:])
source = (root / 'src/video_core/renderer_vulkan/vk_compute_pass.cpp').read_text()
for header in re.findall(r'#include "(video_core/host_shaders/[^\"]+_spv.h)"', source):
    target = out / 'include' / header
    stem = target.name.removesuffix('_spv.h')
    name, stage = stem.rsplit('_', 1)
    shader = root / 'src/video_core/host_shaders' / (name + '.' + stage)
    subprocess.run([os.environ.get('GLSLANGVALIDATOR', 'glslangValidator'), '-V', '--target-env',
                    'vulkan1.1', '--variable-name', stem.upper() + '_SPV', '-o', str(target), str(shader)],
                   check=True, stdout=subprocess.DEVNULL)
PY
for file in vk_query_cache vk_compute_pass vk_scheduler vk_rasterizer; do
    rm -f "$out/$file.o"
    ${CXX:-g++} -std=c++20 -O0 -DFMT_HEADER_ONLY -I "$root/src" -I "$root/externals" \
        -c "$root/src/video_core/renderer_vulkan/$file.cpp" -o "$out/$file.o"
    printf 'compiled real object: %s.cpp\n' "$file"
done
