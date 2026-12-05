#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
# 8.24 (4.1a): the metadata scraper's core and command on recorded answers, no network. Needs catch2,
# nlohmann/json (JSON_INCLUDE) and fmt headers (header-only build).
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
out=${METADATA_SCRAPER_OUT:-/tmp/metadata-scraper-harness}
src=${METADATA_SCRAPER_SRC:-$root/src}
mkdir -p "${out:?}"
scraper="$src/frontend_common/metadata_scraper"
build() {
    rm -f -- "${out:?}/${1:?}"
    # stb.cpp is the build's own stb implementation (JPEG decode only), with its warnings off as
    # in src/common/CMakeLists.txt.
    # shellcheck disable=SC2086
    ${CXX:-g++} -std=c++20 $2 -DFMT_HEADER_ONLY -w -c -I "$src" -I "$root/externals/stb" \
        "$root/src/common/stb.cpp" -o "$out/$1-stb.o"
    # shellcheck disable=SC2086
    ${CXX:-g++} -std=c++20 $2 -DFMT_HEADER_ONLY -Wall -Wextra -Wshadow -Werror \
        -DMETADATA_SCRAPER_FIXTURES="\"$root/tools/metadata-scraper-harness/fixtures\"" \
        -I "$src" -I "$root/externals/stb" -I "${JSON_INCLUDE:-/usr/include}" \
        "$scraper/text.cpp" "$scraper/metadata_writer.cpp" "$scraper/image.cpp" \
        "$scraper/screenscraper.cpp" "$scraper/thegamesdb.cpp" "$scraper/scraper.cpp" \
        "$root/tools/metadata-scraper-harness/cases.cpp" "$out/$1-stb.o" \
        -lCatch2Main -lCatch2 -o "$out/$1"
}
build scraper "-O2"
build scraper-asan "-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"
"$out/scraper" '[metadata-scraper]'
"$out/scraper" '[metadata-scraper]' --order rand --rng-seed 11
"$out/scraper-asan" '[metadata-scraper]' --order rand --rng-seed 12
