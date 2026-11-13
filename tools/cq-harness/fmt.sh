#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Prints a directory whose fmt/ holds the fmt headers the project builds with (12.1.0, as tools/msvc-check fetches
# them): maxwell_3d.h reaches common/logging.h, which the system fmt 9 cannot compile. Reuses tools/msvc-check's
# download when it is there, otherwise fetches the files once into $CQ_OUT/include. A failed fetch is an error.
set -eu
out=${CQ_OUT:-"${TMPDIR:-/tmp}/cq-harness"}
files="args.h base.h chrono.h color.h compile.h core.h format-inl.h format.h os.h ostream.h printf.h ranges.h std.h xchar.h"
for dir in "${MSVC_CHECK_OUT:-${TMPDIR:-/tmp}/msvc-check}/include" "$out/include"; do
    complete=1
    for f in $files; do [ -f "$dir/fmt/$f" ] || complete=0; done
    [ "$complete" = 1 ] && { echo "$dir"; exit 0; }
done
mkdir -p "$out/include/fmt"
for f in $files; do
    curl -sS -f -m 60 -o "$out/include/fmt/$f" "https://raw.githubusercontent.com/fmtlib/fmt/12.1.0/include/fmt/$f" ||
        { rm -f "$out/include/fmt/$f"; echo "cq-harness: could not fetch fmt/$f" >&2; exit 1; }
done
echo "$out/include"
