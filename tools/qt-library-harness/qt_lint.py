# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Cheap source checks for Qt frontend code built with /GR- and C5245 on MSVC:
  - refuses dynamic_cast and typeid anywhere in src/yuzu/ and src/qt_common/;
  - refuses unused internal-linkage functions (anonymous namespace or file-scope static) in the
    theme and game-list files touched by this branch.
Proves itself on built-in negative and positive cases first. Run from the repository root."""
import pathlib
import re
import sys

RTTI_RE = re.compile(r"\b(dynamic_cast|typeid)\b")
FUNC_DEF_RE = re.compile(
    r"([A-Za-z_]\w*)\s*\([^;{}]*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:->[^{;]+)?\{"
)
STATIC_FUNC_RE = re.compile(
    r"\bstatic\s+(?:inline\s+)?(?:[A-Za-z_][\w:<>*&\s]*?\s+)([A-Za-z_]\w*)\s*\([^;{}]*\)\s*(?:noexcept\s*)?\{"
)
KEYWORDS = {"if", "for", "while", "switch", "catch", "sizeof", "alignof", "decltype"}


def strip_comments_and_strings(text: str) -> str:
    out = []
    i = 0
    n = len(text)
    while i < n:
        if text[i : i + 2] == "//":
            while i < n and text[i] != "\n":
                out.append(" ")
                i += 1
        elif text[i : i + 2] == "/*":
            out.append("  ")
            i += 2
            while i < n and text[i : i + 2] != "*/":
                out.append("\n" if text[i] == "\n" else " ")
                i += 1
            if i < n:
                out.append("  ")
                i += 2
        elif text[i] == '"':
            out.append('"')
            i += 1
            while i < n and text[i] != '"':
                if text[i] == "\\" and i + 1 < n:
                    out.append("\n" if text[i + 1] == "\n" else "  ")
                    i += 2
                else:
                    out.append("\n" if text[i] == "\n" else " ")
                    i += 1
            if i < n:
                out.append('"')
                i += 1
        elif text[i] == "'":
            out.append("'")
            i += 1
            while i < n and text[i] != "'":
                if text[i] == "\\" and i + 1 < n:
                    out.append("  ")
                    i += 2
                else:
                    out.append(" ")
                    i += 1
            if i < n:
                out.append("'")
                i += 1
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def find_rtti(text: str):
    clean = strip_comments_and_strings(text)
    hits = []
    for number, line in enumerate(clean.splitlines(), 1):
        m = RTTI_RE.search(line)
        if m:
            hits.append((number, m.group(1)))
    return hits


def find_unused_internal(text: str):
    clean = strip_comments_and_strings(text)
    unused = []
    # 1. Anonymous namespace functions (top-level inside `namespace { ... }`).
    for m in re.finditer(r"\bnamespace\s*\{", clean):
        start = m.end()
        depth = 1
        i = start
        while i < len(clean) and depth > 0:
            if clean[i] == "{":
                depth += 1
            elif clean[i] == "}":
                depth -= 1
            i += 1
        block = clean[start : i - 1]
        bdepth = 0
        j = 0
        while j < len(block):
            if block[j] == "{":
                bdepth += 1
                j += 1
            elif block[j] == "}":
                bdepth -= 1
                j += 1
            elif bdepth == 0:
                fm = FUNC_DEF_RE.match(block, j)
                if fm and fm.group(1) not in KEYWORDS:
                    prefix = block[max(0, j - 30) : fm.start(1)]
                    if not re.search(r"\b(class|struct|enum|union)\b", prefix):
                        name = fm.group(1)
                        before = clean[: start + fm.start(1)]
                        after = clean[start + fm.end(1) :]
                        pat = rf"\b{re.escape(name)}\b"
                        if not re.search(pat, before) and not re.search(pat, after):
                            line = before.count("\n") + 1
                            unused.append((line, name))
                    j = fm.end()
                    bdepth += 1
                else:
                    j += 1
            else:
                j += 1

    # 2. File-scope `static` functions (depth 0 in the file).
    depth = 0
    i = 0
    n = len(clean)
    while i < n:
        if clean[i] == "{":
            depth += 1
            i += 1
        elif clean[i] == "}":
            depth -= 1
            i += 1
        elif depth == 0:
            sm = STATIC_FUNC_RE.match(clean, i)
            if sm and sm.group(1) not in KEYWORDS:
                name = sm.group(1)
                before = clean[: sm.start(1)]
                after = clean[sm.end(1) :]
                pat = rf"\b{re.escape(name)}\b"
                if not re.search(pat, before) and not re.search(pat, after):
                    line = before.count("\n") + 1
                    unused.append((line, name))
                i = sm.end()
                depth += 1
            else:
                i += 1
        else:
            i += 1

    return unused


def selftest():
    rtti_bad = [
        "auto* x = dynamic_cast<QWidget*>(obj);",
        "const auto& info = typeid(*ptr);",
    ]
    rtti_good = [
        "// dynamic_cast is undefined under /GR-",
        'const char* s = "typeid(x)";',
        "auto* x = qobject_cast<QWidget*>(obj);",
    ]
    for sample in rtti_bad:
        if not find_rtti(sample):
            sys.exit(f"qt_lint self-test: RTTI not refused: {sample}")
    for sample in rtti_good:
        if find_rtti(sample):
            sys.exit(f"qt_lint self-test: RTTI refused by mistake: {sample}")

    unused_bad = [
        "namespace { bool IsDirection(int k) { return k == 0; } }\nint f() { return 1; }",
        "static int DeadHelper() { return 42; }\nint main() { return 0; }",
    ]
    unused_good = [
        "namespace { bool IsUsed(int k) { return k == 0; } }\nint f() { return IsUsed(0); }",
        "static int LiveHelper() { return 42; }\nint main() { return LiveHelper(); }",
    ]
    for sample in unused_bad:
        if not find_unused_internal(sample):
            sys.exit(f"qt_lint self-test: unused internal function not refused: {sample}")
    for sample in unused_good:
        if find_unused_internal(sample):
            sys.exit(f"qt_lint self-test: used internal function refused by mistake: {sample}")


def main():
    selftest()

    rtti_files = sorted(
        p
        for root in (pathlib.Path("src/yuzu"), pathlib.Path("src/qt_common"))
        for p in root.rglob("*")
        if p.suffix in {".h", ".hpp", ".cpp", ".cc"}
    )
    rtti_bad = []
    for path in rtti_files:
        for line_no, token in find_rtti(path.read_text(errors="replace")):
            rtti_bad.append(f"{path}:{line_no}: forbidden {token} under /GR-")

    touched_files = (
        sorted(pathlib.Path("src/yuzu/theme").glob("*.cpp"))
        + sorted(pathlib.Path("src/yuzu/game").glob("*.cpp"))
        + sorted(pathlib.Path("src/qt_common/game_list").glob("*.cpp"))
        + [pathlib.Path("src/yuzu/main_window.cpp")]
    )
    unused_bad = []
    for path in touched_files:
        for line_no, name in find_unused_internal(path.read_text(errors="replace")):
            unused_bad.append(f"{path}:{line_no}: unused internal function '{name}' (C5245)")

    if rtti_bad or unused_bad:
        print("qt_lint FAILED:")
        for line in rtti_bad + unused_bad:
            print(" ", line)
        sys.exit(1)

    print(
        f"qt_lint: {len(rtti_files)} files RTTI-clean, "
        f"{len(touched_files)} files C5245-clean, self-test passed"
    )


if __name__ == "__main__":
    main()
