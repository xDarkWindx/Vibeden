#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Cloud run of the cases of the hot path items CQ4 and CQ5 (docs/perf-ledger.md 9.2), the same Catch2 files the
# emulator's test target builds:
#  - src/tests/common/page_filtered_range_set.cpp against the REAL common/page_filtered_range_set.h and
#    common/range_sets.inc (Boost.ICL): the page map against the plain range set;
#  - src/tests/video_core/front_method_class.cpp against the REAL video_core/engines/front_method_class.h and
#    maxwell_3d.h: the method class table against the frozen switches it replaced, and the back-writable methods of
#    video_core/engines/macro_back_writable.h against the frozen executable switch;
#  - src/tests/video_core/front_instance_loop.cpp (C-2, docs/ocarina-walk-design.md 38 and 41.1) against the REAL
#    video_core/engines/front_instance_loop.h: random method streams with and without the instance loop writes the
#    front leaves out, on a replica of the back's draw mode state machine;
#  - src/tests/video_core/front_sim_note.cpp (MD-0, docs/draw-path-plan.md 14.1) against the REAL
#    video_core/engines/front_sim_note.h: what the front notes about the guest memory of each executable 3D method;
#  - src/tests/video_core/descriptor_table.cpp (V2.1, docs/speed-round.md) against the REAL
#    video_core/texture_cache/descriptor_table.h: the deferred clear of Invalidate against a frozen copy of the
#    class that cleared at once, with a stand-in for the guest memory;
#  - src/tests/video_core/view_descriptor_index.cpp (V2.1) against the REAL video_core/texture_cache/view_descriptor_index.h:
#    the reverse index of the channels' view maps against the scan it replaced, frozen in the test.
# -O2 and ASan+UBSan, in the declared order and in random order with the seeds 11 and 12. It does NOT cover the wiring:
# the buffer cache's calls (IsRegionGpuModified, the writers of gpu_modified_ranges) and Maxwell3D::FrontWrite (the
# C-2 test replicates the front's calls to the tracker; it does not run maxwell_3d.cpp), and the texture cache's readers
# of the descriptor tables (VisitImageView, CaptureBank) and its calls to the reverse index (VisitImageView,
# RemoveImageViewReferences).
# Needs Catch2 3, libboost-dev, curl (fmt 12 headers, see fmt.sh) and Python 3 for mutants.py.
#
# Usage: sh tools/cq-harness/run.sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${CQ_OUT:-"${TMPDIR:-/tmp}/cq-harness"}
mkdir -p "${out:?}"
CXX=${CXX:-g++}
fmt_inc=$(sh "$here/fmt.sh")
libs="-lCatch2Main -lCatch2"
# maxwell_3d.h is not warning-clean under g++ (-Wattributes in macro.h, unused parameters in result.h): the table's
# file builds with warnings on but not as errors.
pfr="$root/src/tests/common/page_filtered_range_set.cpp"
fmc="$root/src/tests/video_core/front_method_class.cpp"
fil="$root/src/tests/video_core/front_instance_loop.cpp"
fsn="$root/src/tests/video_core/front_sim_note.cpp"
dt="$root/src/tests/video_core/descriptor_table.cpp"
vdi="$root/src/tests/video_core/view_descriptor_index.cpp"
rm -f -- "$out"/pfr "$out"/pfr-asan "$out"/fmc "$out"/fmc-asan "$out"/fil "$out"/fil-asan "$out"/fsn "$out"/fsn-asan "$out"/dt "$out"/dt-asan "$out"/vdi "$out"/vdi-asan
echo "== build: -O2"
$CXX -std=c++20 -Wall -Wextra -Werror -I "$root/src" -O2 "$pfr" $libs -o "$out/pfr"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" -O2 \
    "$fmc" $libs -o "$out/fmc"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" -O2 \
    "$fil" $libs -o "$out/fil"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" -O2 \
    "$fsn" $libs -o "$out/fsn"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" -O2 \
    "$dt" $libs -o "$out/dt"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" -O2 \
    "$vdi" $libs -o "$out/vdi"
echo "== build: -fsanitize=address,undefined"
san="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -D_GLIBCXX_ASSERTIONS"
$CXX -std=c++20 -Wall -Wextra -Werror -I "$root/src" $san "$pfr" $libs -o "$out/pfr-asan"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" $san \
    "$fmc" $libs -o "$out/fmc-asan"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" $san \
    "$fil" $libs -o "$out/fil-asan"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" $san \
    "$fsn" $libs -o "$out/fsn-asan"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" $san \
    "$dt" $libs -o "$out/dt-asan"
$CXX -std=c++20 -Wall -Wextra -Wno-attributes -Wno-unused-parameter -DFMT_HEADER_ONLY -I "$fmt_inc" -I "$root/src" $san \
    "$vdi" $libs -o "$out/vdi-asan"
total=0
for bin in pfr pfr-asan fmc fmc-asan fil fil-asan fsn fsn-asan dt dt-asan vdi vdi-asan; do
    echo "== run: $bin, declared order"
    "$out/$bin"
    for seed in 11 12; do
        echo "== run: $bin, random order, rng-seed $seed"
        "$out/$bin" --order rand --rng-seed "$seed"
    done
done
for bin in pfr fmc fil fsn dt vdi; do
    n=$("$out/$bin" --list-tests --verbosity quiet | grep -c . || true)
    echo "== cases in $bin: $n listed"
    [ "$n" -gt 0 ] || { echo "FAIL: no case listed in $bin" >&2; exit 1; }
done
echo "cq-harness: all runs passed"
