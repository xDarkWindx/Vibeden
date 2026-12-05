# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Refuses, in the theme code, what reads or builds a std::filesystem::path through the ANSI code page on
Windows while manifests, logs and Qt text are UTF-8:
  - path::string(), generic_string() and native() (read back);
  - a path built or extended from text that is not a literal or PathFromUtf8: a constructor
    std::filesystem::path(x) / fs::path(x) and `dir / x`, `dir /= x` where the left side is named like a
    path (root, dir, path, file, folder).
Use PathFromUtf8, Utf8FromPath (yuzu/theme/path_util.h) and QStringFromPath (yuzu/theme/image.h). A line
that really is ASCII-only (a hex ID, a fixed name) may carry the marker "ascii-only". The checker
proves itself on built-in cases first (it must refuse the bad ones). Run from the repository root."""
import pathlib
import re
import sys

FORBIDDEN = re.compile(r"(\.|->)(generic_)?string\(\)|(\.|->)native\(\)")
# A constructor call: the first argument must be a literal, PathFromUtf8(...) or a std::u8string(...).
CTOR = re.compile(r"(?:std::)?(?:filesystem|fs)::path\s*[({]\s*([^)}\s][^)}]*)")
# `left / right` where `left` looks like a path name; `right` is the operand that follows.
JOIN = re.compile(r"\b\w*(?:root|dir|path|file|folder)\w*\s*/=?\s*([^;,)\s]+(?:\([^)]*\))?)", re.I)
# Common::FS::ToU8String returns a std::u8string, so a path built from it is UTF-8 like the others.
SAFE_OPERAND = re.compile(r'^(?:u8|u|L)?"|^PathFromUtf8\(|^std::u8string\(|^u8"|^Common::FS::ToU8String\(')


def operand_is_safe(operand: str) -> bool:
    return bool(SAFE_OPERAND.match(operand.strip()))


def problems(line: str):
    """The reasons a line is refused (empty when clean)."""
    code = line.split("//", 1)[0]
    found = []
    if FORBIDDEN.search(code):
        found.append("reads a path with string()/generic_string()/native()")
    for match in CTOR.finditer(code):
        if not operand_is_safe(match.group(1)):
            found.append(f"path built from '{match.group(1).strip()}'")
    for match in JOIN.finditer(code):
        if not operand_is_safe(match.group(1)):
            found.append(f"path extended with '{match.group(1).strip()}'")
    return found


def selftest():
    bad = ['auto p = std::filesystem::path(name);', 'return root / name;', 'dir /= text.c_str();',
           'x = canonical_root / std::string("a");', 'auto s = p.string();', 'return fs::path{value};']
    good = ['return canonical_root / PathFromUtf8(rel);', 'auto p = std::filesystem::path(Common::FS::ToU8String(text));', 'auto p = dir / "media";',
            'std::filesystem::path(std::u8string(a, n))', 'const int mid = width / 2;',
            'config_dir / u8"x"', 'auto s = Utf8FromPath(p);']
    for line in bad:
        if not problems(line):
            sys.exit(f"path_lint self-test: not refused: {line}")
    for line in good:
        if problems(line):
            sys.exit(f"path_lint self-test: refused by mistake: {line}")


selftest()
files = sorted(pathlib.Path("src/yuzu/theme").glob("*.[ch]*")) + [
    pathlib.Path("src/qt_common/game_list/library_metadata.cpp")]
bad = []
for path in files:
    for number, line in enumerate(path.read_text().splitlines(), 1):
        if "ascii-only" in line:
            continue
        for reason in problems(line):
            bad.append(f"{path}:{number}: {reason}: {line.strip()}")
if bad:
    print("path_lint FAILED (use the UTF-8 helpers):")
    print("\n".join(bad))
    sys.exit(1)
print(f"path_lint: {len(files)} files clean, self-test passed")
