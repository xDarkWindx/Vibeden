#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Shadow parity pass (docs/native-shader-gaps.md S16.20.2 guard 3, S16.22); an investigation tool, not a harness and
# not emulator code. Over the native programs of an unzipped dump, it reports by opcode where our lowering lets a native
# register inside its own reserve through without the shadow copy (a, b), refuses what the reference fork's operand
# table would shadow (c), accepts an instruction neither table knows with a reserve value in a candidate field (d), or
# shadows what the reference would not (e). Our behaviour is observed on the real LowerToMaxwell result
# (shadow_parity.cpp says how); the oracle is the reference's PrepareRegisterPressure and its requires_shadow field
# rule, applied with our reserve boundary. What it does not answer: whether the reference's table is right (it is
# hand-written too), anything about programs that are not in the dump (no Fire Emblem or Pokopia native program, M11),
# and anything about the instructions of a refused program other than the refused one.
#
# Usage: sh tools/native-lowering-diff/shadow_parity.sh <dump dir> <reference src, e.g. fritchii-v5.8.4's src> [<tree>]
# <tree> is the root of the tree whose lowering is observed (default: this one; a worktree of an older commit for the
# negative control). Runs both barrier modes of the emulator's policy (barrier_noop_fallback on and off).
# Needs g++ with C++20 and Python 3.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
dump=$1
ref=$2
tree=${3:-"$here/../.."}
out=${SHADOW_PARITY_OUT:-"${TMPDIR:-/tmp}/native-shadow-parity"}
mkdir -p "$out"
CXX=${CXX:-g++}
python3 -I "$here/shadow_parity.py" extract "$ref/shader_recompiler/frontend/ampere/lower_to_maxwell.h" "$out/ref_shadow_fields.inc"
# The reference TU sees only the reference's headers (and this tree's common/ for what a sparse checkout lacks). Its
# namespace is renamed: both register_pressure.h define the inline Shader::Ampere::PrepareRegisterPressure, and the
# linker would keep one of the two for both callers (it did: the first run read our table on both sides).
$CXX -std=c++20 -O2 -w -DAmpere=AmpereRef -I "$out" -I "$here" -I "$ref" -I "$here/../../src" -c "$here/shadow_parity_ref.cpp" -o "$out/ref.o"
$CXX -std=c++20 -O2 -w -I "$here" -I "$tree/src" -c "$here/shadow_parity.cpp" -o "$out/ours.o"
$CXX -o "$out/shadow_parity" "$out/ours.o" "$out/ref.o"
for fallback in 1 0; do
    SHADOW_PARITY_FALLBACK=$fallback "$out/shadow_parity" "$dump" | sort > "$out/events_b$fallback.txt"
    echo "######## barrier_noop_fallback=$fallback (register spills on, not geometry)"
    python3 -I "$here/shadow_parity.py" report "$out/events_b$fallback.txt"
done
echo "per-instruction lists: $out/events_b1.txt $out/events_b0.txt"
