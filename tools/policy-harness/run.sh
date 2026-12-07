#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
out=${POLICY_OUT:-"${TMPDIR:-/tmp}/policy-harness"}
mkdir -p "$out"
CXX=${CXX:-g++}
common="-std=c++20 -Wall -Wextra -Werror -pthread -I $root/tools/list-diag-harness/stub -I $root/src"
# compute_write_order.cpp: the pure recipes of the compute_write_order policy (docs/native-shader-gaps.md S16.44).
# native_acquire_fences.cpp: the pure decision of the native_acquire_fences policy (docs/speed-round.md V1.2).
# pipeline_cache_owner.cpp: the pure decision and log line of the vk_pipeline_cache policy (docs/speed-round.md V3.1).
# diag_skip.cpp: what each mode of the diag_skip diagnostic removes (draw path plan 16.1).
# diag_ceiling.cpp: which flush diag_ceiling=early-no-flush leaves out and counts (critical path study 10.3).
# feedback_barrier.cpp: when a draw sampling the bound depth image ends the render pass (policy feedback_barrier).
# gpu_thread_placement.cpp: the masks of gpu_thread_placement=pin (draw path plan 34.1).
# held_write_answer.cpp: what the guest thread asks and remembers with held_write_answer=lock|mirror (draw path plan 11).
# read_traps.cpp, read_trap_pages.cpp: the buffer cache's and the core's side of native_read_back=trap (draw path plan 32.182).
# read_downloads.cpp: the read downloads in flight of native_read_back=trap-async (draw path plan 32.186).
# fence_rewrites.cpp: the GPU writes over a fence copy in flight (critical path study 10.159 SB2-B2).
# download_lots.cpp: the download lots by packet position of download_lots=positional (critical path study 10.152 SB2).
# submit_in_packet.cpp: the render thread's submission in a packet and the recording tick (critical path study 10.152 SB3).
src="$root/src/tests/common/policy.cpp $root/src/tests/common/policy_session_peer.cpp $root/src/tests/video_core/compute_write_order.cpp $root/src/tests/video_core/native_acquire_fences.cpp $root/src/tests/video_core/pipeline_cache_owner.cpp $root/src/tests/video_core/held_write_answer.cpp $root/src/tests/video_core/diag_skip.cpp $root/src/tests/video_core/diag_ceiling.cpp $root/src/tests/video_core/feedback_barrier.cpp $root/src/tests/video_core/gpu_thread_placement.cpp $root/src/tests/video_core/read_traps.cpp $root/src/tests/core/read_trap_pages.cpp $root/src/tests/video_core/read_downloads.cpp $root/src/tests/video_core/fence_rewrites.cpp $root/src/tests/video_core/download_lots.cpp $root/src/tests/video_core/submit_in_packet.cpp"
# One object per source, built in parallel and only when the source or a header it includes changed (the compiler
# writes the dependency list next to each object). POLICY_JOBS: parallel jobs (default: all processors). The single-call
# build recompiled all the sources for every change.
jobs=${POLICY_JOBS:-$(nproc 2>/dev/null || echo 2)}

build() {
    name=$1
    shift
    obj="$out/obj-$name"
    mkdir -p "$obj"
    {
        printf 'CXX := %s\nFLAGS := %s %s\nLIBS := -lCatch2Main -lCatch2\nBIN := %s\n' "$CXX" "$common" "$*" "$out/$name"
        printf 'OBJS :=\n'
        for file in $src; do
            # The directory is part of the object name: two test files may share a base name.
            stem=$(basename "$(dirname "$file")")-$(basename "$file" .cpp)
            printf 'OBJS += %s/%s.o\n%s/%s.o: %s\n\t$(CXX) $(FLAGS) -MMD -MP -c $< -o $@\n' "$obj" "$stem" "$obj" "$stem" "$file"
        done
        printf '$(BIN): $(OBJS)\n\t$(CXX) $(FLAGS) $(OBJS) $(LIBS) -o $@\n-include $(OBJS:.o=.d)\n'
    } > "$obj/Makefile.new"
    # A changed flag set or file list rebuilds everything: the objects depend on the makefile's text.
    if ! cmp -s "$obj/Makefile.new" "$obj/Makefile"; then
        rm -f "$obj"/*.o
        mv "$obj/Makefile.new" "$obj/Makefile"
    fi
    make -s -j "$jobs" -f "$obj/Makefile" "$out/$name"
}

rm -f "$out/ph" "$out/ph-asan"
printf '== build: -O2\n'
build ph -O2
printf '== build: ASan+UBSan\n'
build ph-asan -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
python3 "$here/scenarios.py" "$out/ph" "$out/ph-asan"
