#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds and runs isa_bits.cpp (it says the three measurements and their limits) over a dump, writing the report to
# <out>/isa_bits.txt and a count of its sections to stdout.
#
# Usage: sh tools/native-lowering-diff/isa_bits.sh <dump dir> [modes, default s1g1b1,s1g1bN]
#   <dump dir>: python3 -I tools/dumps/shader_zip.py extract <dir> (docs/dumps/README.md), outside the repository.
#   LOWERING_PROBE_OUT: the output and build directory (default ${TMPDIR:-/tmp}/native-lowering-probe).
# Takes minutes (every set bit of every distinct encoding lowers its program again). Exit 2 on a build failure.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { echo "usage: $0 <dump dir> [modes]" >&2; exit 2; }
out=${LOWERING_PROBE_OUT:-"${TMPDIR:-/tmp}/native-lowering-probe"}
mkdir -p "$out"
rm -f "$out/isa_bits"
${CXX:-g++} -std=c++20 -O2 -w -pthread -I "$here/../../src" "$here/isa_bits.cpp" -o "$out/isa_bits" ||
    { echo "build failed" >&2; exit 2; }
"$out/isa_bits" "$1" "${2:-s1g1b1,s1g1bN}" > "$out/isa_bits.txt"
head -1 "$out/isa_bits.txt"
for kind in "no-row all" "no-row accepted" "unknown all" "unknown accepted" "set-ignored"; do
    echo "$kind: $(grep -c "^$kind " "$out/isa_bits.txt" || true) opcodes"
done
echo "# report: $out/isa_bits.txt"
