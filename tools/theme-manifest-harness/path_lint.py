# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Refuses std::filesystem::path::string(), generic_string() and native() in the theme code: on Windows
they use the ANSI code page while manifests, logs and Qt text are UTF-8. Use PathFromUtf8,
Utf8FromPath (yuzu/theme/path_util.h) and QStringFromPath (yuzu/theme/image.h). A line that really is
ASCII-only may carry the marker "ascii-only". Run from the repository root."""
import pathlib
import re
import sys

FORBIDDEN = re.compile(r"(\.|->)(generic_)?string\(\)|(\.|->)native\(\)")
files = sorted(pathlib.Path("src/yuzu/theme").glob("*.[ch]*")) + [
    pathlib.Path("src/qt_common/game_list/library_metadata.cpp")]
bad = []
for path in files:
    for number, line in enumerate(path.read_text().splitlines(), 1):
        if FORBIDDEN.search(line) and "ascii-only" not in line:
            bad.append(f"{path}:{number}: {line.strip()}")
if bad:
    print("path_lint FAILED (use the UTF-8 helpers):")
    print("\n".join(bad))
    sys.exit(1)
print(f"path_lint: {len(files)} files clean")
