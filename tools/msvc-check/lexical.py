# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Lexical rules of msvc-check that a clang -fsyntax-only run cannot see (README.md, "Qt keyword step" and "Member hides a
template parameter"). Both work on text with comments, strings and character literals blanked; neither compiles anything.

Qt keyword step: the Qt headers define emit/slots/signals/foreach/forever as macros, so a project header that a Qt
translation unit reaches and that uses one of those words as an identifier is rewritten there (MSVC breaks on it, or worse,
compiles `!emit(x)` as a comma expression). Reachability is computed at the base commit and on the working tree.

Member hides a template parameter: in the out-of-class definition of a member template, a class member of the same name
hides the template parameter (MSVC C2182/C2447, clang does not diagnose it).

RTTI: the build compiles with /GR- (MSVC) and -fno-rtti, so `dynamic_cast` and `typeid` on a polymorphic object throw
`std::__non_rtti_object` / `std::bad_typeid` at run time (the N2 `list_cut_target=verify` abort in the FE, 2026-12-01).

Everything that cannot be decided is returned as a `not checked` or `failed` line, never dropped."""
import collections
import os
import re
import subprocess

SRC_SUFFIXES = (".cpp", ".cc", ".h", ".hpp")
QT_WORDS = re.compile(r"\b(emit|slots|signals|foreach|forever)\b")
INCLUDE = re.compile(r'^[ \t]*(#)[ \t]*include[ \t]*(["<])([^">\n]+)[">]', re.M)
BLANK = re.compile(r"""R"([^(\s]*)\(.*?\)\1"|//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'""", re.S)


def blank(text):
    """Comments, string, character and raw string literals become spaces; newlines stay, so line numbers hold."""
    return BLANK.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)


class ReadError(Exception):
    pass


class Tree:
    """The files under src/ of one side (a revision, or the working tree) and a cached reader of them."""

    def __init__(self, root, rev):
        self.root, self.rev = root, rev
        self.cache = {}
        if rev is None:
            out = subprocess.run(["git", "-C", root, "ls-files", "-z", "--cached", "--others", "--exclude-standard",
                                  "--", "src"], capture_output=True, text=True, check=True).stdout
            self.files = {p for p in out.split("\0") if p and os.path.lexists(os.path.join(root, p))}
        else:
            out = subprocess.run(["git", "-C", root, "ls-tree", "-r", "--name-only", "-z", rev, "src"],
                                 capture_output=True, text=True, check=True).stdout
            self.files = {p for p in out.split("\0") if p}

    def raw(self, path):
        if path not in self.cache:
            try:
                if self.rev is None:
                    with open(os.path.join(self.root, path), encoding="utf-8", errors="replace") as f:
                        self.cache[path] = f.read()
                else:
                    run = subprocess.run(["git", "-C", self.root, "show", f"{self.rev}:{path}"], capture_output=True)
                    if run.returncode:
                        raise OSError(run.stderr.decode(errors="replace").strip() or f"git show exited {run.returncode}")
                    self.cache[path] = run.stdout.decode("utf-8", errors="replace")
            except OSError as e:
                raise ReadError(f"{path}: could not read ({e})") from e
        return self.cache[path]

    def blanked(self, path):
        key = ("blank", path)
        if key not in self.cache:
            self.cache[key] = blank(self.raw(path))
        return self.cache[key]

    def includes(self, path, angle=True):
        """Project files that path includes, resolved against its own directory and then src/ (the others are system or
        third-party headers). Includes inside comments or literals are not includes."""
        text, clean, found = self.raw(path), self.blanked(path), []
        for m in INCLUDE.finditer(text):
            if clean[m.start(1)] != "#" or (m[2] == "<" and not angle):
                continue
            for cand in (os.path.normpath(os.path.join(os.path.dirname(path), m[3])), "src/" + m[3]):
                if cand in self.files:
                    found.append(cand)
                    break
        return found


# ---- Qt keyword step ----------------------------------------------------------------------------------------------

def qt_roots(tree):
    """Directories whose CMakeLists.txt links a Qt6:: target."""
    roots = []
    for path in sorted(tree.files):
        if path.endswith("/CMakeLists.txt") and path.count("/") >= 2:
            code = "\n".join(l.split("#", 1)[0] for l in tree.raw(path).splitlines())
            if "Qt6::" in code:
                roots.append(os.path.dirname(path))
    return roots


def exempt(path, roots):
    return any(path.startswith(r + "/") for r in roots)


def reach(tree, roots):
    """path -> predecessor (None for a seed) of every file a Qt root file reaches. Unreadable files go to failures."""
    parent, failures = {}, []
    stack = [p for p in sorted(tree.files) if p.endswith(SRC_SUFFIXES) and exempt(p, roots)]
    for p in stack:
        parent[p] = None
    stack.reverse()
    queue = collections.deque(reversed(stack))
    while queue:
        f = queue.popleft()
        try:
            incs = tree.includes(f)
        except ReadError as e:
            failures.append(f"[failed] {e}")
            continue
        for i in incs:
            if i not in parent:
                parent[i] = f
                queue.append(i)
    return parent, failures


def chain_text(parent, path):
    chain = []
    while path is not None:
        chain.append(path)
        path = parent[path]
    chain.reverse()
    via = f" via {' -> '.join(chain[1:-1])}" if len(chain) > 2 else ""
    return f"reached from {chain[0]}{via}"


def qt_step(root, base, changed_lines, all_lines=False):
    """Returns dict: roots, scanned, findings, notes, failures."""
    out = {"roots": [], "scanned": 0, "findings": [], "notes": [], "failures": []}
    work, old = Tree(root, None), Tree(root, base)
    try:
        roots = qt_roots(work)
        old_roots = qt_roots(old)
    except ReadError as e:
        out["failures"].append(f"[failed] {e}")
        return out
    out["roots"] = roots
    if not roots:
        out["notes"].append("[not checked] Qt keyword step: no src directory links Qt6:: in its CMakeLists.txt")
        return out
    parent, fails = reach(work, roots)
    old_parent, old_fails = reach(old, old_roots)
    out["failures"] += fails + [f"{f} (at {base})" for f in old_fails]
    preexisting = 0
    for path in sorted(parent):
        if exempt(path, roots):
            continue
        try:
            clean = work.blanked(path)
        except ReadError as e:
            if f"[failed] {e}" not in out["failures"]:
                out["failures"].append(f"[failed] {e}")
            continue
        out["scanned"] += 1
        hits = [(n, m[1]) for n, line in enumerate(clean.splitlines(), 1) for m in QT_WORDS.finditer(line)]
        if not hits:
            continue
        everything = all_lines or path not in old_parent  # newly reachable: no line of it was ever built through Qt
        wanted = None if everything or path not in old.files else changed_lines(path)
        for n, word in hits:
            if everything or wanted is None or n in wanted:
                out["findings"].append(f"{path}:{n}: Qt keyword macro '{word}' ({chain_text(parent, path)})")
            else:
                preexisting += 1
    if preexisting:
        out["notes"].append(f"[qt-keywords] {preexisting} hit(s) already present at {base[:12]} in files reachable there "
                            f"(not findings)")
    return out


# ---- Member hides a template parameter ------------------------------------------------------------------------------

KEYWORDS = set("""if for while switch return sizeof alignof alignas decltype noexcept operator static_assert requires
template public private protected default delete new const constexpr consteval constinit static virtual explicit inline
typename class struct enum union using typedef friend override final mutable volatile extern void int bool char short
long float double signed unsigned auto else do case goto throw typeid this nullptr true false register thread_local
wchar_t char8_t char16_t char32_t""".split())


def match_close(s, i, open_ch, close_ch, stop=""):
    """Index of the bracket that closes the one at s[i], or -1 (also when a char of stop comes first)."""
    depth = 0
    while i < len(s):
        c = s[i]
        if c == open_ch:
            depth += 1
        elif c == close_ch and not (close_ch == ">" and s[i - 1] == "-"):
            depth -= 1
            if depth == 0:
                return i
        elif c in stop:
            return -1
        i += 1
    return -1


def template_params(head):
    """Names of the typename/class parameters of a template head's contents."""
    parts, depth, cur = [], 0, ""
    for c in head:
        if c in "<([{":
            depth += 1
        elif c in ">)]}":
            depth -= 1
        if c == "," and depth == 0:
            parts.append(cur)
            cur = ""
        else:
            cur += c
    parts.append(cur)
    names = []
    for p in parts:
        m = re.match(r"\s*(?:typename|class)\s*(?:\.\.\.)?\s*([A-Za-z_]\w*)?\s*(?:=.*)?$", p, re.S)
        if m and m[1]:
            names.append(m[1])
    return names


def flatten(body):
    """Class body with everything nested ((...), {...}, [...], template argument lists) emptied, keeping the brackets."""
    out, i = [], 0
    pairs = {"(": ")", "{": "}", "[": "]"}
    while i < len(body):
        c = body[i]
        if c in pairs:
            j = match_close(body, i, c, pairs[c])
            out.append(c + pairs[c])
            i = (j if j >= 0 else len(body)) + 1
        else:
            out.append(c)
            i += 1
    text = "".join(out)
    pos = 0
    while True:
        m = re.compile(r"(?<!operator)(?<=\w)\s*<").search(text, pos)
        if not m:
            return text
        j = match_close(text, m.end() - 1, "<", ">", stop=";{}")
        if j < 0:
            pos = m.end()
            continue
        text = text[:m.end() - 1] + "<>" + text[j + 1:]
        pos = m.end()


def member_names(body):
    """Names a class body declares at its own level: functions, data members, nested types, aliases."""
    names = set()
    t = flatten(body)
    t = re.sub(r"\boperator\s*\(\s*\)", "operator", t)
    t = re.sub(r"\boperator\s*[-+*/%^&|~!=<>,\[\]]+", "operator ", t)
    t = re.sub(r"\boperator\s+[\w:<>\s*&]+?(?=\s*\()", "operator", t)
    names.update(re.findall(r"\busing\s+(\w+)\s*=", t))
    names.update(re.findall(r"\busing\s+[\w:<>]+::(\w+)\s*;", t))
    t = re.sub(r"\busing\b[^;]*;", ";", t)
    t = re.sub(r"\bfriend\b[^;]*;", ";", t)
    names.update(re.findall(r"\b(?:class|struct|union|enum)\s+(?:(?:class|struct)\s+)?(\w+)", t))
    t = re.sub(r"=[^;,]*", "", t)  # initializers are not declarations
    names.update(re.findall(r"~?\b([A-Za-z_]\w*)\s*\(\)", t))
    names.update(re.findall(r"(?<![\w:~])([A-Za-z_]\w*)\s*(?=\[\]|\{\}|;|,|:(?!:))", t))
    return names - KEYWORDS


def class_body(tree, path, cls):
    """Text of the first `class|struct cls {...}` found in path, then in the files it includes with quotes (breadth first)."""
    pat = re.compile(r"\b(?:class|struct)\s+(?:\w+\s+)?" + re.escape(cls) + r"\b(?!\s*::)\s*(?:final\s*)?(?:<[^;{]*>\s*)?"
                     r"(?::(?!:)[^;{]*)?\{")
    seen, queue = {path}, collections.deque([path])
    while queue:
        f = queue.popleft()
        s = tree.blanked(f)
        for m in pat.finditer(s):
            if s[:m.start()].rstrip().endswith("enum"):
                continue
            j = match_close(s, m.end() - 1, "{", "}")
            if j > 0:
                return f, s[m.end():j]
        for i in tree.includes(f, angle=False):
            if i not in seen:
                seen.add(i)
                queue.append(i)
    return None, None


QUALIFIED = re.compile(r"((?:[A-Za-z_]\w*\s*(?:<(?:[^<>;{}]|<[^<>;{}]*>)*>\s*)?::\s*)+)(~?[A-Za-z_]\w*)\s*$")


def definitions(s):
    """(first line, line of the name, class, member, parameter names) of each out-of-class member template definition."""
    starts = [m.start() for m in re.finditer(r"\btemplate\s*<", s)]
    line_of = lambda pos: s.count("\n", 0, pos) + 1
    consumed, found = set(), []
    for start in starts:
        if start in consumed:
            continue
        pos, params = start, []
        while True:  # one or more template heads (class template, then member template)
            m = re.compile(r"\s*template\s*<").match(s, pos)
            if not m:
                break
            consumed.add(m.start() + len(m[0]) - len(m[0].lstrip()))
            j = match_close(s, m.end() - 1, "<", ">")
            if j < 0:
                pos = None
                break
            params += template_params(s[m.end():j])
            pos = j + 1
        if pos is None or not params:
            continue
        i, begin = pos, pos
        while i < len(s) and s[i] not in ";{}":
            if s[i] == "(":
                q = QUALIFIED.search(s[begin:i])
                if q:
                    pieces = [re.sub(r"<.*", "", p).strip() for p in re.split(r"::", re.sub(r"<(?:[^<>]|<[^<>]*>)*>", "", q[1]))]
                    pieces = [p for p in pieces if p]
                    found.append((line_of(start), line_of(i), pieces[-1] if pieces else "", q[2], params))
                    break
                j = match_close(s, i, "(", ")")
                if j < 0:
                    break
                i = j
            i += 1
    return found


def template_step(tree, files, wanted_of):
    """tree: working-tree Tree. files: changed C++ paths. wanted_of(path) -> set of changed lines or None (all).
    Returns dict: examined, findings, notes (not checked lines), failures."""
    out = {"examined": 0, "findings": [], "notes": [], "failures": []}
    for path in files:
        try:
            s = tree.blanked(path)
        except ReadError as e:
            out["failures"].append(f"[failed] {e}")
            continue
        defs = definitions(s)
        wanted = wanted_of(path) if defs else None  # None: every line counts
        for first, line, cls, member, params in defs:
            if wanted is not None and not any(first <= n <= line for n in wanted):
                continue
            out["examined"] += 1
            try:
                where, body = class_body(tree, path, cls)
            except ReadError as e:
                out["failures"].append(f"[failed] {e}")
                continue
            if body is None:
                out["notes"].append(f"[not checked] {path}:{line}: template definition {cls}::{member}: no class body "
                                    f"'{cls}' in the file or its quoted includes")
                continue
            members = member_names(body)
            for p in params:
                if p in members:
                    out["findings"].append(f"{path}:{line}: template parameter '{p}' is hidden by member {cls}::{p} in "
                                           f"this out-of-class definition (MSVC C2182/C2447)")
    out["findings"] = list(dict.fromkeys(out["findings"]))
    return out


# ---- RTTI (the build has none) ---------------------------------------------------------------------------------------

RTTI_WORDS = re.compile(r"\b(dynamic_cast|typeid)\b")
RTTI_EXEMPT = "src/yuzu/"  # the Qt frontend is compiled with RTTI on its own terms; everything else follows src/CMakeLists.txt


def rtti_step(tree, files, wanted_of):
    """tree: working-tree Tree. files: changed paths (any suffix). wanted_of(path) -> set of changed lines or None (all).
    Returns dict: examined, findings, notes, failures. Comments and literals are blanked, so a comment that names the
    word is not a hit."""
    out = {"examined": 0, "findings": [], "notes": [], "failures": []}
    for path in files:
        if not path.startswith("src/") or path.startswith(RTTI_EXEMPT) or path not in tree.files:
            continue
        try:
            clean = tree.blanked(path)
        except ReadError as e:
            out["failures"].append(f"[failed] {e}")
            continue
        out["examined"] += 1
        wanted = wanted_of(path)
        for n, line in enumerate(clean.splitlines(), 1):
            if wanted is not None and n not in wanted:
                continue
            for m in RTTI_WORDS.finditer(line):
                out["findings"].append(f"{path}:{n}: '{m[1]}' needs RTTI and the build has none (/GR-, -fno-rtti): it throws "
                                       f"std::__non_rtti_object / std::bad_typeid at run time; keep the type in a field")
    return out
