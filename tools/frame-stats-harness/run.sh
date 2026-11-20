#!/bin/sh -e

# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later

# Builds src/tests/video_core/frame_stats.cpp (the same Catch2 file the emulator's test target
# builds) against the REAL src/video_core/frame_stats.h three times (optimised, ThreadSanitizer,
# AddressSanitizer + UndefinedBehaviorSanitizer) and runs each build. The header has no Vulkan, no
# log and no real clock or file system, so there are no stand-ins.
# Needs Catch2 3 (catch2 / libcatch2-dev).
#
# Usage: tools/frame-stats-harness/run.sh
# Env:   FRAME_STATS_OUT  build directory (default ${TMPDIR:-/tmp}/frame-stats-harness)
#        FRAME_STATS_ONLY the name of one build to run: o2, tsan or asan (default: all three)

# The shebang's -e does not apply when the script is run as "sh run.sh"; set it here so a failing build
# or test always stops the script with a non-zero status instead of reaching the success line.
set -e

here=$(cd "$(dirname "$0")" && pwd)
out=${FRAME_STATS_OUT:-"${TMPDIR:-/tmp}/frame-stats-harness"}
only=${FRAME_STATS_ONLY:-all}
mkdir -p "$out"

CXX=${CXX:-g++}
common="-std=c++20 -Wall -Wextra -Werror -pthread -I $here/../../src"
src="$here/../../src/tests/video_core/frame_stats.cpp $here/../../src/tests/video_core/download_staging.cpp $here/../../src/tests/video_core/staging_invalidate.cpp $here/../../src/tests/video_core/composite_owner.cpp $here/../../src/tests/video_core/work_outcomes.cpp $here/../../src/tests/video_core/draw_end_outcomes.cpp $here/../../src/tests/video_core/fence_wait_stats.cpp $here/../../src/tests/video_core/shader_build_stats.cpp $here/../../src/tests/video_core/pipeline_cache_compaction.cpp $here/../../src/tests/video_core/contiguous_run_cache.cpp $here/../../src/tests/video_core/draw_path_stats.cpp $here/../../src/tests/video_core/macro_read_sim.cpp $here/../../src/tests/video_core/macro_read_md.cpp $here/../../src/tests/video_core/macro_effects.cpp $here/../../src/tests/video_core/macro_on_back.cpp $here/../../src/tests/video_core/compute_entry_class.cpp $here/../../src/tests/video_core/gpu_wait_origins.cpp $here/../../src/tests/video_core/unified_memory_eligibility.cpp $here/../../src/tests/video_core/draw_shortcuts.cpp $here/../../src/tests/video_core/quiet_pages.cpp $here/../../src/tests/video_core/ring_shortcuts.cpp $here/../../src/tests/video_core/draw_sides.cpp $here/../../src/tests/video_core/draw_split.cpp $here/../../src/tests/video_core/draw_side_worker.cpp $here/../../src/tests/video_core/buffer_commands.cpp $here/../../src/tests/video_core/render_thread.cpp $here/../../src/tests/video_core/render_view.cpp $here/../../src/tests/video_core/uniform_stream_reuse.cpp $here/../../src/tests/video_core/geometry_binding_memo.cpp $here/../../src/tests/video_core/acquire_answer.cpp $here/../../src/tests/video_core/ring_publish.cpp $here/../../src/tests/video_core/oom_fallback.cpp $here/../../src/tests/common/commit_wait.cpp $here/../../src/tests/video_core/pending_framebuffer_removals.cpp"
libs="-lCatch2Main -lCatch2"

build_run() {
    name=$1
    shift
    if [ "$only" != all ] && [ "$only" != "$name" ]; then
        return 0
    fi
    echo "== build: $name"
    $CXX $common "$@" $src $libs -o "$out/fsh-$name"
    echo "== run: $name"
    "$out/fsh-$name"
}

build_run o2 -O2
build_run tsan -O1 -g -fsanitize=thread
build_run asan -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
