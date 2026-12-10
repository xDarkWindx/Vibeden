#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -Isrc -I"${JSON_INCLUDE:-/usr/include}" \
    src/yuzu/theme/catalog.cpp src/yuzu/theme/choice.cpp src/yuzu/theme/manifest.cpp src/yuzu/theme/overlay.cpp src/yuzu/theme/host_metrics.cpp src/yuzu/theme/package.cpp src/yuzu/theme/sheet.cpp src/yuzu/theme/panel_state.cpp src/yuzu/theme/status.cpp src/yuzu/theme/style.cpp tools/theme-manifest-harness/manifest.cpp -o "$out/test"
"$out/test"
python3 tools/theme-manifest-harness/schema_check.py
python3 tools/theme-manifest-harness/path_lint.py
