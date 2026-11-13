#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The proof of a pure move in the native lowering (native-shader-gaps.md S16.7, S16-D1): builds hash.cpp against this
# tree and writes, sorted, one line per native program of the dump and lowering mode (12 modes; hash.cpp says which)
# with a digest of the complete LoweredProgram. Equal files before and after a change mean every member of every result
# is equal in every mode, over this corpus only (forms the corpus lacks need their test cases).
#
# Usage: [LOWERING_FORM_BITS=refuse|warn] [LOWERING_REPORT=1] sh tools/native-lowering-diff/proof.sh <dump dir> <digest file> [<baseline digest file>]
#   LOWERING_FORM_BITS: the form-bits mode of every lowering (default refuse; native-shader-gaps.md S16.14). The lines
#   digest the members before the form-bits report either way, so both modes compare against an older baseline.
#   LOWERING_REPORT=1: each line also carries the mode and the report members (hash.cpp says the columns).
#   <dump dir>: python3 -I tools/dumps/shader_zip.py extract <dir> (docs/dumps/README.md), outside the repository.
#   With a baseline, compares the two files (cmp) and lists the first differing lines; exit 1 when they differ.
# Exit 2 on a build failure or when the dump holds no native program.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root="$here/../.."
[ $# -ge 2 ] || { echo "usage: $0 <dump dir> <digest file> [<baseline>]" >&2; exit 2; }
dump=$1
digests=$2
out=${LOWERING_PROOF_OUT:-"${TMPDIR:-/tmp}/native-lowering-proof"}
mkdir -p "$out"
rm -f "$out/hash"
${CXX:-g++} -std=c++20 -O1 -w -I "$root/src" "$here/hash.cpp" -o "$out/hash" || { echo "build failed" >&2; exit 2; }
report=""
[ "${LOWERING_REPORT:-0}" = 1 ] && report=report
"$out/hash" "$dump" "${LOWERING_FORM_BITS:-refuse}" $report | LC_ALL=C sort > "$digests"
programs=$(cut -d' ' -f1 "$digests" | sort -u | wc -l)
modes=$(cut -d' ' -f2 "$digests" | sort -u | wc -l)
[ "$programs" -gt 0 ] || { echo "no native programs in $dump" >&2; exit 2; }
echo "programs: $programs, modes: $modes, lines: $(wc -l < "$digests"), accepted lines: $(grep -c ' OK ' "$digests" || true)"
echo "sha256: $(sha256sum "$digests" | cut -d' ' -f1)  $digests"
if [ $# -ge 3 ]; then
    if cmp -s "$3" "$digests"; then
        echo "EQUAL to the baseline $3"
    else
        echo "DIFFERENT from the baseline $3:"
        diff "$3" "$digests" | head -20
        exit 1
    fi
fi
