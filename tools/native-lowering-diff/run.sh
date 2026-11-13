#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Differential acceptance of the native shader lowering: runs our lower_to_maxwell.h and a reference fork's over the
# native programs a game dumped (dump_guest_shaders writes <titleid>_native_<base>_rejected_at_<off>.bin for the
# rejected ones and <titleid>_native_<base>_brx_stage<N>.bin for indirect branches), and prints, per program, whether
# each one lowers it and why not. It answers "which of our rejections does the reference accept", not "is either
# translation correct": acceptance is not correctness (AGENTS 8).
#
# Usage: sh tools/native-lowering-diff/run.sh <dump dir> <reference src dir, e.g. a Fritchii or Eglantine checkout's src>
# LOWERING_DIFF_ALL=1 takes every native .bin, not only the rejected ones (S16.1). A sparse reference checkout gets the
# headers it lacks (common/) from this tree. Needs g++ with C++20 and libfmt.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
dump=$1
ref=$2
out=${LOWERING_DIFF_OUT:-"${TMPDIR:-/tmp}/native-lowering-diff"}
mkdir -p "$out"
CXX=${CXX:-g++}
$CXX -std=c++20 -O1 -w -I "$here/../../src" "$here/drv.cpp" -o "$out/ours"
$CXX -std=c++20 -O1 -w -DEGLANTINE -I "$ref" -I "$here/../../src" "$here/drv.cpp" -o "$out/ref" -lfmt
"$out/ours" "$dump" | sort > "$out/ours.txt"
"$out/ref" "$dump" | sort > "$out/ref.txt"
n=$(wc -l < "$out/ours.txt")
[ "$n" -gt 0 ] || { echo "no native programs found in $dump" >&2; exit 2; }
echo "programs: $n; ours accept $(grep -c ' OK ' "$out/ours.txt" || true), reference accepts $(grep -c ' OK ' "$out/ref.txt" || true)"
# Lines are "<file> OK 0 -" or "<file> REJ <offset> <opcode> <reason>"; joined, ours come first.
echo "== our rejections the reference accepts, by opcode and our reason (the work list of S16.4)"
join "$out/ours.txt" "$out/ref.txt" | awk '$2=="REJ" && $(NF-2)=="OK"' | cut -d' ' -f4- | sed 's/ OK 0 -$//' |
    sed 's/^/opcode 0x/' | sort | uniq -c | sort -rn
echo "== our rejections the reference rejects too, by our opcode and reason"
join "$out/ours.txt" "$out/ref.txt" | awk '$2=="REJ" && $(NF-2)!="OK"' | cut -d' ' -f4 | sort | uniq -c | sort -rn
echo "== the reference's rejections, by its opcode and reason"
grep ' REJ ' "$out/ref.txt" | cut -d' ' -f4- | sed 's/^/opcode 0x/' | sort | uniq -c | sort -rn
echo "programs only the reference rejects: $(join "$out/ours.txt" "$out/ref.txt" | awk '$2=="OK" && $0 ~ / REJ /' | wc -l)"
echo "per-program lists: $out/ours.txt $out/ref.txt"
