# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Cheap source checks for Qt frontend code built with /GR- and C5245 on MSVC:
  - refuses dynamic_cast and typeid anywhere in src/yuzu/ and src/qt_common/;
  - refuses unused internal-linkage functions (anonymous namespace or file/namespace-scope static)
    in the theme, game-list, input/controller, per-game config and git-modified files under
    src/yuzu/ and src/qt_common/.
Proves itself on built-in negative and positive cases first. Run from the repository root."""
import pathlib
import re
import subprocess
import sys

RTTI_RE = re.compile(r"\b(dynamic_cast|typeid)\b")
FUNC_DEF_RE = re.compile(
    r"([A-Za-z_]\w*)\s*\([^;{}]*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:->[^{;]+)?\{"
)
STATIC_FUNC_RE = re.compile(
    r"\bstatic\s+(?:inline\s+)?(?:[A-Za-z_][\w:<>*&\s]*?[\s*&])([A-Za-z_]\w*)\s*\([^;{}]*\)\s*(?:noexcept\s*)?\{"
)
NAMESPACE_OPEN_RE = re.compile(r"\bnamespace(?:\s+([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*))?\s*\{")
KEYWORDS = {"if", "for", "while", "switch", "catch", "sizeof", "alignof", "decltype"}


def is_digit_separator(text: str, i: int) -> bool:
    if i == 0 or i + 1 >= len(text):
        return False
    if text[i - 1] not in "0123456789abcdefABCDEF" or text[i + 1] not in "0123456789abcdefABCDEF":
        return False
    # UTF-8 char literal prefix `u8'...'` ends with '8'.
    if i >= 2 and text[i - 2 : i] == "u8" and (
        i == 2 or not (text[i - 3].isalnum() or text[i - 3] == "_")
    ):
        return False
    return True


def is_raw_string_start(text: str, i: int) -> bool:
    if text[i : i + 2] != 'R"':
        return False
    if i == 0:
        return True
    prev = text[i - 1]
    if not (prev.isalnum() or prev == "_"):
        return True
    for prefix in ("u8", "u", "U", "L"):
        plen = len(prefix)
        if i >= plen and text[i - plen : i] == prefix:
            before = i - plen
            if before == 0 or not (text[before - 1].isalnum() or text[before - 1] == "_"):
                return True
    return False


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
        elif is_raw_string_start(text, i):
            paren = text.find("(", i + 2)
            delim = text[i + 2 : paren] if paren != -1 else ""
            if (
                paren != -1
                and len(delim) <= 16
                and not any(c.isspace() or c in ")\\" for c in delim)
            ):
                end_marker = ")" + delim + '"'
                end = text.find(end_marker, paren + 1)
                if end != -1:
                    span_end = end + len(end_marker)
                    out.append('"')
                    for ch in text[i + 1 : span_end - 1]:
                        out.append("\n" if ch == "\n" else " ")
                    out.append('"')
                    i = span_end
                    continue
            out.append(text[i])
            i += 1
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
            if is_digit_separator(text, i):
                out.append(text[i])
                i += 1
                continue
            out.append("'")
            i += 1
            while i < n and text[i] != "'":
                if text[i] == "\\" and i + 1 < n:
                    out.append("\n" if text[i + 1] == "\n" else "  ")
                    i += 2
                else:
                    out.append("\n" if text[i] == "\n" else " ")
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


NON_TYPE_BEFORE = {"return", "case", "throw", "co_return", "delete", "else"}
QUAL_TAIL_RE = re.compile(r"([A-Za-z_]\w*(?:\s*::\s*[A-Za-z_]\w*)*)$")


def is_valid_free_occurrence(clean: str, pos: int, ns_parts: tuple[str, ...]) -> bool:
    before = clean[max(0, pos - 120) : pos].rstrip()
    if before.endswith((".", "->", ".*", "->*")):
        return False
    if before.endswith("::"):
        qual_tail = before[:-2].rstrip()
        qm = QUAL_TAIL_RE.search(qual_tail)
        if not qm:
            return len(ns_parts) == 0
        qual_parts = tuple(re.split(r"\s*::\s*", qm.group(1)))
        return len(ns_parts) >= len(qual_parts) and ns_parts[-len(qual_parts) :] == qual_parts
    return True


def has_free_reference(
    clean: str, def_start: int, def_end: int, name: str, ns_parts: tuple[str, ...] = ()
) -> bool:
    pat = re.compile(rf"\b{re.escape(name)}\b")
    def_tail = re.compile(
        r"\s*\([^(){};]*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:override\s*)?(?:->[^{;]+)?(\{|;)"
    )
    type_before = re.compile(r"(?:[*&>\]\s]|^)\s*([A-Za-z_]\w*)[*&\s]*$")
    for segment, offset in ((clean[:def_start], 0), (clean[def_end:], def_end)):
        for m in pat.finditer(segment):
            pos = offset + m.start()
            if not is_valid_free_occurrence(clean, pos, ns_parts):
                continue
            tail = def_tail.match(clean, offset + m.end())
            if tail:
                raw_prefix = clean[max(0, pos - 60) : pos]
                prefix = re.split(r"[;{}]|^\s*#[^\n]*\n|\n\s*#[^\n]*\n", raw_prefix)[-1]
                tb = type_before.search(prefix)
                if tb and tb.group(1) not in NON_TYPE_BEFORE:
                    continue
            return True
    return False


def find_unused_internal(text: str):
    clean = strip_comments_and_strings(text)
    unused = []
    seen_defs = set()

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
                        def_start = start + fm.start(1)
                        def_end = start + fm.end(1)
                        seen_defs.add(def_start)
                        if not has_free_reference(clean, def_start, def_end, name):
                            line = clean[:def_start].count("\n") + 1
                            unused.append((line, name))
                    j = fm.end()
                    bdepth += 1
                else:
                    j += 1
            else:
                j += 1

    # 2. File-scope and named-namespace-scope `static` functions.
    depth = 0
    ns_scopes: dict[int, tuple[str, ...]] = {0: ()}
    i = 0
    n = len(clean)
    while i < n:
        if clean[i] == "{":
            depth += 1
            i += 1
        elif clean[i] == "}":
            ns_scopes.pop(depth, None)
            depth = max(0, depth - 1)
            i += 1
        elif depth in ns_scopes:
            nm = NAMESPACE_OPEN_RE.match(clean, i)
            if nm:
                parent_ns = ns_scopes[depth]
                parts = tuple(nm.group(1).split("::")) if nm.group(1) else ()
                depth += 1
                ns_scopes[depth] = parent_ns + parts
                i = nm.end()
                continue
            sm = STATIC_FUNC_RE.match(clean, i)
            if sm and sm.group(1) not in KEYWORDS:
                name = sm.group(1)
                def_start = sm.start(1)
                def_end = sm.end(1)
                if def_start not in seen_defs and not has_free_reference(
                    clean, def_start, def_end, name, ns_scopes[depth]
                ):
                    line = clean[:def_start].count("\n") + 1
                    unused.append((line, name))
                i = sm.end()
                depth += 1
            else:
                i += 1
        else:
            i += 1

    return unused


def git_modified_cpp():
    paths = []
    commands = [
        ["git", "diff", "--name-only", "HEAD"],
        ["git", "diff", "--name-only", "--cached"],
        ["git", "diff-tree", "--no-commit-id", "--name-only", "-r", "HEAD"],
        ["git", "diff", "--name-only", "origin/dev...HEAD"],
    ]
    for cmd in commands:
        try:
            out = subprocess.check_output(cmd, text=True, stderr=subprocess.DEVNULL)
        except (OSError, subprocess.SubprocessError):
            continue
        for line in out.splitlines():
            p = pathlib.Path(line.strip())
            if (
                p.suffix == ".cpp"
                and (p.parts[:2] == ("src", "yuzu") or p.parts[:2] == ("src", "qt_common"))
                and p.is_file()
            ):
                paths.append(p)
    return paths


def selftest():
    rtti_bad = [
        ("auto* x = dynamic_cast<QWidget*>(obj);", 1),
        ("const auto& info = typeid(*ptr);", 1),
        ("const int n = 1'000;\nconst auto& info = typeid(k);", 2),
        ("const char c = '\\\n';\nconst auto& info = typeid(k);", 3),
    ]
    rtti_good = [
        "// dynamic_cast is undefined under /GR-",
        'const char* s = "typeid(x)";',
        'const char* raw = R"cpp("typeid(x)")cpp";',
        "auto* x = qobject_cast<QWidget*>(obj);",
    ]
    for sample, expected_line in rtti_bad:
        hits = find_rtti(sample)
        if not hits or hits[0][0] != expected_line:
            sys.exit(f"qt_lint self-test: RTTI not refused at line {expected_line}: {sample}")
    for sample in rtti_good:
        if find_rtti(sample):
            sys.exit(f"qt_lint self-test: RTTI refused by mistake: {sample}")

    unused_bad = [
        "namespace { bool IsDirection(int k) { return k == 0; } }\nint f() { return 1; }",
        "static int DeadHelper() { return 42; }\nint main() { return 0; }",
        "namespace DesktopTheme {\nstatic const int* AsBackgroundLayer(const int* w) { return w; }\n"
        "int f(const Obj& o) { return o.AsBackgroundLayer(); }\n}",
        "namespace { void helper() {} }\nstruct S { void helper() {} };\nvoid f(S s) { s. helper(); }",
        "namespace { void helper() {} }\nstruct S { static void helper() {} };\nvoid f() { S :: helper(); }",
        "namespace { void helper() {} }\nstruct S { static void helper() {} };\nvoid f() { S /*c*/::/*c*/ helper(); }",
    ]
    unused_good = [
        "namespace { bool IsUsed(int k) { return k == 0; } }\nint f() { return IsUsed(0); }",
        "static int LiveHelper() { return 42; }\nint main() { return LiveHelper(); }",
        "namespace DesktopTheme {\nstatic const int* AsBackgroundLayer(const int* w) { return w; }\n"
        "const int* f(const int* p) { return AsBackgroundLayer(p); }\n}",
        "namespace N { static void helper() {} }\nvoid f() { N::helper(); }",
        "namespace N { static void helper() {} }\nvoid f() { N :: helper(); }",
    ]
    for sample in unused_bad:
        if not find_unused_internal(sample):
            sys.exit(f"qt_lint self-test: unused internal function not refused: {sample}")
    for sample in unused_good:
        if find_unused_internal(sample):
            sys.exit(f"qt_lint self-test: used internal function refused by mistake: {sample}")


def collect_touched_files():
    fixed = (
        sorted(pathlib.Path("src/yuzu/theme").glob("*.cpp"))
        + sorted(pathlib.Path("src/yuzu/game").glob("*.cpp"))
        + sorted(pathlib.Path("src/qt_common/game_list").glob("*.cpp"))
        + [
            pathlib.Path("src/yuzu/main_window.cpp"),
            pathlib.Path("src/yuzu/util/controller_navigation.cpp"),
            pathlib.Path("src/yuzu/configuration/configure_input_player.cpp"),
            pathlib.Path("src/yuzu/configuration/configure_per_game.cpp"),
            pathlib.Path("src/yuzu/configuration/configure_per_game_addons.cpp"),
        ]
    )
    seen = set()
    ordered = []
    for p in fixed + sorted(git_modified_cpp()):
        if p not in seen:
            seen.add(p)
            ordered.append(p)
    return ordered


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

    touched_files = collect_touched_files()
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
