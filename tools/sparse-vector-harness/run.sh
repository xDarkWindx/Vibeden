#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The region bookkeeping, page decision (StepFor, CommitPageWith) of the SparseLargeVector fault handler and ZeroRegion (game-notes.md G1, round 6): builds
# src/tests/common/sparse_large_vector.cpp with the real src/common/sparse_large_vector.{h,cpp}, ASan+UBSan, and with
# MUTANTS=1 applies the seven mutations of the header one at a time (each must fail a case). The Windows handler and the
# decommit ZeroRegion no longer does are not reachable here. Needs g++, Catch2 3 and the fmt 10 headers of the IR suite.
# Usage: [MUTANTS=1] sh tools/sparse-vector-harness/run.sh     Env: SPARSE_VECTOR_OUT (default ${TMPDIR:-/tmp}/sparse-vector)
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${SPARSE_VECTOR_OUT:-"${TMPDIR:-/tmp}/sparse-vector"}
fmt="${TMPDIR:-/tmp}/native-ir/fmtinc"
[ -d "$fmt" ] || { echo "sparse-vector-harness: no fmt headers in $fmt (run tools/native-shader-harness/ir_suite.sh once)"; exit 2; }
mkdir -p "$out"
build() {
    ${CXX:-g++} -std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -w -DFMT_HEADER_ONLY -I "$fmt" \
        -I "$root/src" "$root/src/tests/common/sparse_large_vector.cpp" "$root/src/common/sparse_large_vector.cpp" \
        "$root/tools/hwacod-harness/stubs.cpp" -lCatch2Main -lCatch2 -o "$out/test"
}
build
"$out/test" '[sparse-large-vector]'
[ "${MUTANTS:-0}" = 1 ] || exit 0
header="$root/src/common/sparse_large_vector.h"
cp "$header" "$out/header.orig"
trap 'cp "$out/header.orig" "$header"' EXIT
killed=0
for mutant in end-inclusive base-in-bytes zero-past-end whole-pages-kept read-downgrades write-skips-upgrade read-commits-readonly; do
    python3 -I - "$header" "$mutant" <<'PY'
import sys
path, name = sys.argv[1:]
old, new = {
    "end-inclusive": ("page < region.second", "page <= region.second"),
    "base-in-bytes": ("return region.first == base >> page_bits;", "return region.first == base;"),
    "zero-past-end": ("(std::min)(HostPageSize, end - page)", "HostPageSize"),
    "read-downgrades": ("(write ? writable : readable) ? PageStep::Keep", "(write ? writable : false) ? PageStep::Keep"),
    "write-skips-upgrade": ("(write ? writable : readable) ? PageStep::Keep", "(write ? true : readable) ? PageStep::Keep"),
    "read-commits-readonly": ("return ops.Commit(addr, true);", "return ops.Commit(addr, write);"),
    "whole-pages-kept": ("std::memset(reinterpret_cast<void*>(page), 0, (std::min)(HostPageSize, end - page));",
                         "if (end - page < HostPageSize) std::memset(reinterpret_cast<void*>(page), 0, end - page);"),
}[name]
text = open(path).read()
assert text.count(old) == 1, name
open(path, "w").write(text.replace(old, new))
PY
    build
    if "$out/test" '[sparse-large-vector]' > "$out/mutant.log" 2>&1; then
        echo "$mutant: SURVIVED"
    elif grep -q 'failed' "$out/mutant.log"; then
        echo "$mutant: killed"; killed=$((killed + 1))
    else
        echo "$mutant: crashed (not a kill)"
    fi
    cp "$out/header.orig" "$header"
done
echo "sparse-vector mutants: $killed of 7 killed"
[ "$killed" = 7 ]
