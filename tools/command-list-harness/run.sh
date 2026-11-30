#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH= cd -- "$here/../.." && pwd)
out=${CMD_DIAG_OUT:-/tmp/command-list-harness}
only=${CMD_DIAG_ONLY:-all}
mkdir -p "$out"
CXX=${CXX:-g++}
# System installations work by default. Local official Catch2 amalgamation is supported for
# restricted cloud images: CMD_DIAG_CATCH_DIR (contains catch2/catch_test_macros.hpp + .cpp).
includes="${CMD_DIAG_INCLUDES:-}"
catch_dir=${CMD_DIAG_CATCH_DIR:-}
libs="-lCatch2Main -lCatch2"
if [ -n "$catch_dir" ]; then
    includes="$includes -I $catch_dir"
    libs="$out/catch.o"
    if [ ! -f "$out/catch.o" ]; then
        $CXX -std=c++20 -O2 -pthread -I "$catch_dir/catch2" -c "$catch_dir/catch_amalgamated.cpp" -o "$out/catch.o"
    fi
fi
common="-std=c++20 -pthread -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter -DFMT_HEADER_ONLY -ffunction-sections -fdata-sections $includes"
python3 -I "$here/extract.py" "$out/puller.cpp"
for build in o2 tsan asan; do
    if [ "$only" != all ] && [ "$only" != "$build" ]; then continue; fi
    case "$build" in
        o2) flags="-O2";;
        tsan) flags="-O1 -g -fsanitize=thread";;
        asan) flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all";;
    esac
    echo "== build $build (recipe + actual pusher/puller/ring)"
    rm -f "$out/cmd-$build" "$out/integration-$build"
    $CXX $common $flags -I "$root/src" "$root/src/tests/video_core/command_list_diag.cpp" "$root/src/tests/video_core/list_page_copies.cpp" $libs -o "$out/cmd-$build"
    $CXX $common $flags -I "$here/fakes" -I "$out" -I "$root/src" "$root/src/video_core/dma_pusher.cpp" "$root/src/video_core/gpu_split.cpp" "$root/src/video_core/gpu_thread_placement.cpp" "$out/puller.cpp" "$here/integration.cpp" $libs -Wl,--gc-sections -o "$out/integration-$build"
    $CXX $common $flags -I "$root/src" "$here/memory_read_view.cpp" -o "$out/memory-read-view-$build"
    echo "== run $build"
    "$out/memory-read-view-$build"
    for binary in "$out/cmd-$build" "$out/integration-$build"; do
        "$binary" --order lex
        "$binary" --order rand --rng-seed 11
        "$binary" --order rand --rng-seed 12
    done
    # The cases of native_acquire_fences=idle are hidden from the runs above and run alone here with their policies named
    # (read once; idle and native_read_back=trap-early are the defaults since draw-path-plan.md 32.215, but the cases do
    # not lean on them): with native_read_back=trap-early (idle in effect on native channels, 32.202) and with read back at
    # fence (idle in effect as quiet).
    for order in "--order lex" "--order rand --rng-seed 11" "--order rand --rng-seed 12"; do
        # shellcheck disable=SC2086
        EDEN_POLICY=native_acquire_fences=idle,native_read_back=trap-early "$out/integration-$build" "[fences-idle]" $order
        # shellcheck disable=SC2086
        EDEN_POLICY=native_acquire_fences=idle,native_read_back=fence "$out/integration-$build" "[fences-idle-fence]" $order
    done
done
