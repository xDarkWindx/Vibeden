#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds the pure tests of the GPU-written command lists, stage 1 (docs/gpu-produced-data-plan.md 15.13 and 15.15),
# also in the emulator's test target, against the REAL headers: src/tests/video_core/gpu_written_pages.cpp
# (video_core/gpu_written_pages.h), src/tests/video_core/gpu_written_list.cpp (video_core/gpu_written_list.h) and
# src/tests/video_core/gpu_written_registry.cpp (video_core/buffer_cache/gpu_written_registry.h, with the real
# Common::RangeSet). -O2 and ASan+UBSan with _GLIBCXX_ASSERTIONS, in the declared order and in random
# order with the seeds 11 and 12. Then cache_hooks.cpp: the real CPU write hooks of buffer_cache.h (WriteMemory,
# CachedWriteMemory, OnCPUWrite, NoteCpuWriteApplied, and the positive read of 15.44 with RasterizerVulkan's order;
# copied unchanged by extract_hooks.py) on a stand-in cache, with the
# real registry, Compose and Core::GPUDirtyMemoryManager at the grains 4 and 64 (15.36 with 15.38; the stub of
# core/device_memory_manager.h is the list-diag harness's). It does not cover the split, the DmaPusher, the rasterizer's
# wrappers nor the rest of the buffer cache.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${GPU_WRITTEN_LISTS_OUT:-"${TMPDIR:-/tmp}/gpu-written-lists-harness"}
mkdir -p "${out:?}"
CXX=${CXX:-g++}
tests="$here/../../src/tests/video_core"
src="$tests/gpu_written_pages.cpp $tests/gpu_written_list.cpp $tests/gpu_written_registry.cpp $tests/list_page_copies.cpp $tests/guest_write_notice.cpp"
tags='[gpu-written-pages],[gpu-written-list],[gpu-written-registry],[list-page-copies],[guest-write-notice]'
common="-std=c++20 -Wall -Wextra -Werror -I $here/../../src"
rm -f -- "${out:?}/gwl" "${out:?}/gwl-asan"
echo "== build: -O2"
$CXX $common -O2 $src -lCatch2Main -lCatch2 -o "$out/gwl"
echo "== build: -fsanitize=address,undefined, -D_GLIBCXX_ASSERTIONS"
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -D_GLIBCXX_ASSERTIONS $src -lCatch2Main -lCatch2 -o "$out/gwl-asan"
for bin in gwl gwl-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin" "$tags"
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" "$tags" --order rand --rng-seed "$seed"
    done
done
total=$("$out/gwl" "$tags" --list-tests --verbosity quiet | grep -c . || true)
echo "== cases: $total listed"
[ "$total" -gt 0 ] || { echo "FAIL: no case listed" >&2; exit 1; }

hooks_src=${GPU_WRITTEN_LISTS_CACHE:-"$here/../../src/video_core/buffer_cache/buffer_cache.h"}
rm -f -- "${out:?}/cache_hooks_extracted.inc" "${out:?}/hooks" "${out:?}/hooks-asan"
hooks_rasterizer=${GPU_WRITTEN_LISTS_RASTERIZER:-"$here/../../src/video_core/renderer_vulkan/vk_rasterizer.cpp"}
python3 -I "$here/extract_hooks.py" "$hooks_src" "$hooks_rasterizer" "$out/cache_hooks_extracted.inc"
hooks_common="-I $here/../list-diag-harness/stub -I $out -pthread $common"
echo "== build: cache hooks, -O2"
$CXX $hooks_common -O2 "$here/cache_hooks.cpp" -lCatch2Main -lCatch2 -o "$out/hooks"
echo "== build: cache hooks, -fsanitize=address,undefined, -D_GLIBCXX_ASSERTIONS"
$CXX $hooks_common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -D_GLIBCXX_ASSERTIONS \
    "$here/cache_hooks.cpp" -lCatch2Main -lCatch2 -o "$out/hooks-asan"
for bin in hooks hooks-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin" '[gpu-written-hooks]'
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" '[gpu-written-hooks]' --order rand --rng-seed "$seed"
    done
done
hooks_total=$("$out/hooks" '[gpu-written-hooks]' --list-tests --verbosity quiet | grep -c . || true)
echo "== cache hook cases: $hooks_total listed"
[ "$hooks_total" -gt 0 ] || { echo "FAIL: no cache hook case listed" >&2; exit 1; }
echo "== keep writers: the call sites the cloud cannot compile (BC3-B7)"
python3 -I "$here/keep_sites.py" --self-test
echo "gpu-written-lists-harness: all runs passed"
