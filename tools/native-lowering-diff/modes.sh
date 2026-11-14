#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Investigation tools for the barrier modes of the native lowering (docs/native-shader-gaps.md S15.16, S15.22); not a
# harness. Over an unzipped dump (accepted_stage*.bin, rejected_at_*.bin and brx_stage*.bin with their .txt):
#   hash.cpp:    the lowered words of every program, with geometry off and on, in this tree (with the policy argument on)
#                and, given a second tree, in that one: a program the base accepts must lower to the same words here;
#   cfg_cmp.cpp: for every program both modes lower, the per-thread control flow the real Maxwell CFG builds, at native
#                granularity with BSSY/BSYNC/BREAK transparent, and the words of every other instruction, token mode
#                against the forced no-op mode. An observation of the corpus, not a proof (S15-D6: equal edges do not make
#                equal active lanes).
# Usage: sh tools/native-lowering-diff/modes.sh <dump dir> [<base tree>]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
dump=$1
out=${LOWERING_MODES_OUT:-"${TMPDIR:-/tmp}/native-lowering-modes"}
mkdir -p "$out"
NATIVE_IR_OUT="$out/nir" NATIVE_IR_BUILD_ONLY=1 sh "$root/tools/native-shader-harness/ir_suite.sh"
n="$out/nir"
flags="-std=c++20 -O1 -g0 -w -DFMT_HEADER_ONLY -I $n/fmtinc -I $n/spvinc"
g++ $flags -I "$root/src" -c "$here/cfg_cmp.cpp" -o "$out/cfg_cmp.o"
g++ -o "$out/cfg_cmp" "$out/cfg_cmp.o" "$n"/obj/*.o -pthread -Wl,--unresolved-symbols=ignore-all 2>/dev/null
hash_flags() { echo -DLEGACY_WORDS; grep -q "barrier_noop_fallback" "$1/src/shader_recompiler/frontend/ampere/lower_to_maxwell.h" && echo -DBARRIER_NOOP_FALLBACK || true; }
g++ -std=c++20 -O1 -w $(hash_flags "$root") -I "$root/src" "$here/hash.cpp" -o "$out/hash"
# No pipe from a producer: the status of hash is the script's (S16.48, S16-B1); a failure stops here.
"$out/hash" "$dump" > "$out/hash.raw"
sort "$out/hash.raw" > "$out/hash.txt"
if [ $# -ge 2 ]; then
    g++ -std=c++20 -O1 -w $(hash_flags "$2") -I "$2/src" "$here/hash.cpp" -o "$out/hash_base"
    "$out/hash_base" "$dump" > "$out/hash_base.raw"
    sort "$out/hash_base.raw" > "$out/hash_base.txt"
    awk '{print $1"/"$2, $3, $4}' "$out/hash_base.txt" > "$out/hash_base.key"
    awk '{print $1"/"$2, $3, $4}' "$out/hash.txt" > "$out/hash.key"
    echo "== lowered words, base -> this tree (a program the base accepts must lower to the same words)"
    join -j 1 "$out/hash_base.key" "$out/hash.key" |
        awk '{ if ($2=="OK") print ($3==$5 && $4=="OK" ? "accepted-before same" : "accepted-before CHANGED"); else print "refused-before -> " $4 }' |
        sort | uniq -c
fi
"$out/cfg_cmp" "$dump" > "$out/cfg.txt"
echo "== token mode against the forced no-op mode"
awk '{print $2, $3, $4}' "$out/cfg.txt" | sort | uniq -c
echo "per-program lists: $out/hash.txt $out/cfg.txt"
