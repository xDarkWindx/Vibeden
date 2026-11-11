#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compiles the production bc_encoder.comp and astc_decoder.comp, validates their SPIR-V and runs
# them on Vulkan against the oracle of inventory 7.11.7/7.11.9. No device is a failure, never a pass.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${BC_ENCODER_OUT:-/tmp/bc-encoder-harness}
mkdir -p "$out"
encoder=${BC_ENCODER_SHADER:-$root/src/video_core/host_shaders/bc_encoder.comp}
decoder=$root/src/video_core/host_shaders/astc_decoder.comp
# The production flags (host_shaders/CMakeLists.txt): -V defines VULKAN, SPIR-V 1.3.
${GLSLANGVALIDATOR:-glslangValidator} -V -DUseUniformBlock=1 --target-env spirv1.3 -o "$out/encoder.spv" "$encoder"
${GLSLANGVALIDATOR:-glslangValidator} -V -DUseUniformBlock=1 --target-env spirv1.3 -o "$out/decoder.spv" "$decoder"
${SPIRV_VAL:-spirv-val} --target-env vulkan1.1 "$out/encoder.spv"
${SPIRV_VAL:-spirv-val} --target-env vulkan1.1 "$out/decoder.spv"
rm -f "$out/gpu"
${CXX:-g++} -std=c++20 -O2 -Wall -Wextra -Werror -I "$root/src" \
    "$root/tools/bc-encoder-harness/gpu.cpp" -lCatch2Main -lCatch2 -l:libvulkan.so.1 -o "$out/gpu"
export BC_ENCODER_SPV="$out/encoder.spv" ASTC_DECODER_SPV="$out/decoder.spv"
"$out/gpu" '[bc-encoder-ref]'
"$out/gpu" '[bc-encoder-gpu]'
# The oracle and the fixture again under ASan+UBSan, random order (seed 11). The Vulkan driver
# itself is not instrumented; leak detection is off because the loader keeps allocations.
rm -f "$out/gpu-asan"
${CXX:-g++} -std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra -Werror \
    -I "$root/src" "$root/tools/bc-encoder-harness/gpu.cpp" -lCatch2Main -lCatch2 -l:libvulkan.so.1 -o "$out/gpu-asan"
ASAN_OPTIONS=detect_leaks=0 "$out/gpu-asan" '[bc-encoder-ref],[bc-encoder-gpu]' --order rand --rng-seed 11
