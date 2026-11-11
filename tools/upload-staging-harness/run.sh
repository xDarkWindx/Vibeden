#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Inventory 7.11-B4: the real reuse logic of the Vulkan staging pool with the texture cache's guard.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${UPLOAD_STAGING_OUT:-/tmp/upload-staging-harness}
mkdir -p "${out:?}"
python3 -I "$root/tools/upload-staging-harness/extract.py" \
    "${UPLOAD_STAGING_POOL:-$root/src/video_core/renderer_vulkan/vk_staging_buffer_pool.cpp}" "$out/extracted.inc"
build() {
    rm -f -- "${out:?}/${1:?}"
    ${CXX:-g++} -std=c++20 $2 -Wall -Wextra -Werror -I "$out" -I "$root/src" \
        "$root/tools/upload-staging-harness/pool.cpp" -lCatch2Main -lCatch2 -o "$out/$1"
}
build pool "-O2"
build pool-asan "-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"
"$out/pool" '[upload-staging]'
"$out/pool" '[upload-staging]' --order rand --rng-seed 11
"$out/pool-asan" '[upload-staging]' --order rand --rng-seed 12
