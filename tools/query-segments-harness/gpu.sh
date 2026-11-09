#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${QUERY_SEGMENTS_OUT:-/tmp/query-segments-harness}
mkdir -p "$out"
shader=${QUERY_SEGMENTS_SHADER:-$root/src/video_core/host_shaders/queries_segment_sum.comp}
${GLSLANGVALIDATOR:-glslangValidator} -V --target-env vulkan1.1 -o "$out/segment.spv" "$shader"
${SPIRV_VAL:-spirv-val} --target-env vulkan1.1 "$out/segment.spv"
rm -f "$out/gpu"
${CXX:-g++} -std=c++20 -O2 -Wall -Wextra -Werror -I "$root/src" \
    "$root/tools/query-segments-harness/gpu.cpp" -lCatch2Main -lCatch2 -l:libvulkan.so.1 -o "$out/gpu"
export QUERY_SEGMENTS_SPV="$out/segment.spv"
"$out/gpu" '[query-segments-gpu]'
