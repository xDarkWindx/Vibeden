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
# guest_memory_import.cpp: the memory type, alignment and byte-compare decisions of the guest_memory_import=probe diagnostic (unified memory plan 4, UM-0).
# diag_skip.cpp: what each mode of the diag_skip diagnostic removes (draw path plan 16.1).
# guest_counter_inline.cpp: the arithmetic of guest_counter_read=inline against plain (draw path plan 34).
# gpu_thread_placement.cpp: the masks of gpu_thread_placement=pin (draw path plan 34.1).
# held_write_answer.cpp: what the guest thread asks and remembers with held_write_answer=lock|mirror (draw path plan 11).
src="$root/src/tests/common/policy.cpp $root/src/tests/common/policy_session_peer.cpp $root/src/tests/video_core/compute_write_order.cpp $root/src/tests/video_core/native_acquire_fences.cpp $root/src/tests/video_core/pipeline_cache_owner.cpp $root/src/tests/video_core/held_write_answer.cpp $root/src/tests/video_core/guest_memory_import.cpp $root/src/tests/video_core/diag_skip.cpp $root/src/tests/video_core/gpu_thread_placement.cpp $root/src/tests/core/guest_counter_inline.cpp"
rm -f "$out/ph" "$out/ph-asan"
printf '== build: -O2\n'
$CXX $common -O2 $src -lCatch2Main -lCatch2 -o "$out/ph"
printf '== build: ASan+UBSan\n'
$CXX $common -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $src -lCatch2Main -lCatch2 -o "$out/ph-asan"
python3 "$here/scenarios.py" "$out/ph" "$out/ph-asan"
