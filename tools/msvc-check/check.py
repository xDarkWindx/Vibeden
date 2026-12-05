#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""clang approximation of the MSVC warnings the project builds as errors, limited to changed lines.

Called by run.sh. For each changed C++ file under src/ (a .cpp directly, a header through a one-line translation unit),
run clang -fsyntax-only with the warnings that correspond to the MSVC /we list and report the diagnostics that land on
changed lines. A file that clang cannot parse (missing dependency, generated header, platform code) is reported as
"partial" or "not checked" with the reason: nothing is dropped in silence. A compiler run that exits nonzero (or dies from a
signal) without a diagnostic this script recognizes is "failed", never "checked": it makes the run exit 3, whatever else it
found. Exit 1 when there is a finding and no failure, 0 otherwise.
"""
import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # python -I does not add the script directory
import lexical  # noqa: E402

# clang flag -> the MSVC warning it stands in for. -Wshadow-uncaptured-local (a lambda parameter or local that hides
# an outer local the lambda does not capture) is left out: MSVC accepts it, and lower_to_maxwell.h has such lines. Only diagnostics carrying one of these flags (or a plain error on a
# changed line) are findings; other clang warnings are not part of the MSVC build and are ignored on purpose.
FLAG_TO_MSVC = {
    "-Wshadow": "C4456/C4457/C4458/C4459",
    "-Wshadow-field": "C4458",
    "-Wshadow-field-in-constructor": "C4457",
    "-Wshadow-field-in-constructor-modified": "C4457",
    "-Wsign-compare": "C4388/C4389",
    "-Wshorten-64-to-32": "C4244",
    "-Wimplicit-int-conversion": "C4244/C4242",
    "-Wimplicit-float-conversion": "C4244",
    "-Wfloat-conversion": "C4244",
    "-Wswitch": "C4062",
    "-Wunused-variable": "C4189",
    "-Wunused-but-set-variable": "C4189",
    "-Wunused-function": "C4505/C5245",
    "-Wunused-lambda-capture": "C5233",
    "-Wunused-value": "C4555",
    "-Wcomma": "C4547/C4549",
    "-Wnon-virtual-dtor": "C4265",
    "-Wdelete-non-abstract-non-virtual-dtor": "C4265",
    "-Wreorder-ctor": "C5038",
}
# C4244/C4242 are errors only in these targets (src/*/CMakeLists.txt). A conversion finding in a .cpp elsewhere is
# printed as information; in a header it counts, since the header may be compiled by one of these targets.
CONVERSION_TARGETS = ("src/video_core/", "src/audio_core/", "src/core/", "src/hid_core/")
CONVERSION_FLAGS = {"-Wshorten-64-to-32", "-Wimplicit-int-conversion", "-Wimplicit-float-conversion",
                    "-Wfloat-conversion"}

CLANG_FLAGS = ["-std=c++20", "-fsyntax-only", "-fno-color-diagnostics", "-ferror-limit=0", "-DFMT_HEADER_ONLY",
               "-Wno-everything", "-Wshadow-all", "-Wsign-compare", "-Wshorten-64-to-32",
               "-Wimplicit-int-conversion", "-Wimplicit-float-conversion", "-Wfloat-conversion", "-Wswitch",
               "-Wunused-variable", "-Wunused-but-set-variable", "-Wunused-function", "-Wunused-lambda-capture",
               "-Wunused-value", "-Wcomma", "-Wnon-virtual-dtor", "-Wdelete-non-abstract-non-virtual-dtor",
               "-Wreorder-ctor"]

DIAG = re.compile(r"^(?P<path>[^:\s][^:]*):(?P<line>\d+):(?P<col>\d+): (?P<kind>fatal error|error|warning): "
                  r"(?P<msg>.*?)(?: \[(?P<flag>-W[^,\]]+)[^\]]*\])?$")
NOTE = re.compile(r"^(?P<path>[^:\s][^:]*):(?P<line>\d+):(?P<col>\d+): note: previous declaration is here$")
# The flags whose diagnostic is "this declaration hides that one" and carries a note pointing at the hidden one.
SHADOW_FLAGS = {"-Wshadow", "-Wshadow-field", "-Wshadow-field-in-constructor", "-Wshadow-field-in-constructor-modified"}
MISSING = re.compile(r"'([^']+)' file not found")
SOURCES = (".cpp", ".cc")
HEADERS = (".h", ".hpp")


def git(root, *args):
    return subprocess.run(["git", "-C", root, *args], check=True, capture_output=True, text=True).stdout


def changed_lines(root, base, path):
    """Added or modified line numbers of path in the working tree relative to base."""
    lines = set()
    for m in re.finditer(r"^@@ -\d+(?:,\d+)? \+(\d+)(?:,(\d+))? @@", git(root, "diff", "-U0", "--no-color", base,
                                                                            "--", path), re.M):
        start, count = int(m.group(1)), int(m.group(2) or "1")
        lines.update(range(start, start + count))
    return lines


def changed_files(root, base):
    tracked = git(root, "diff", "--name-only", "--diff-filter=AMR", base, "--", "src").split()
    untracked = git(root, "ls-files", "--others", "--exclude-standard", "--", "src").split()
    return sorted(set(tracked) | set(untracked)), set(untracked)


def source_line(path, number):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            for i, text in enumerate(f, 1):
                if i == number:
                    return text
    except OSError:
        pass
    return ""


def check(root, include, path, wanted, deletion_only=False, changed_of=None):
    """Returns (status, reason, findings, info). status: checked | partial | not checked | failed.

    deletion_only: the file has removed lines and no added ones; it is compiled and an error on any line is a finding
    (a removed brace breaks lines that did not change), warnings are not reported (no line was added).

    changed_of(relative path) -> changed line numbers (None = every line) of any file of the change: a shadow warning on
    an unchanged line is a finding when the declaration it hides is on a changed line (a member added to a header, a
    global added elsewhere): the changed line broke the unchanged one, and it is the change that must be checked."""
    full = os.path.join(root, path)
    includes = ["-I", os.path.join(root, "src"), "-I", include, "-I", os.path.join(root, "externals")]
    # Headers the repository itself carries under their own include roots (glad for the OpenGL files, tz for
    # core.cpp, stb for the files that include common/stb.h): without them those files stopped at "not checked"
    # and the user's build was their first check.
    for vendored in ("glad/include", "tz", "stb"):
        includes += ["-I", os.path.join(root, "externals", vendored)]
    if path.endswith(HEADERS):
        tu = tempfile.NamedTemporaryFile("w", suffix=".cpp", delete=False)
        tu.write(f'#include "{full}"\n')
        tu.close()
        cmd = ["clang++", *CLANG_FLAGS, *includes, tu.name]
    else:
        tu = None
        cmd = ["clang++", *CLANG_FLAGS, *includes, full]
    try:
        try:
            run = subprocess.run(cmd, capture_output=True, text=True)
        except OSError as e:
            return "failed", f"could not run clang++: {e}", [], []
        out = run.stderr
    finally:
        if tu:
            os.unlink(tu.name)
    findings, info, other_errors, missing = [], [], [], None
    hiding = None  # text of an unchanged-line shadow warning whose "previous declaration" note has not come yet
    root_real = os.path.realpath(root)
    for raw in out.splitlines():
        n = NOTE.match(raw)
        if n and hiding:
            hidden = os.path.relpath(os.path.realpath(n["path"]), root_real)
            hidden_lines = changed_of(hidden) if hidden.startswith("src" + os.sep) else set()  # system headers never change
            if hidden_lines is None or int(n["line"]) in hidden_lines:
                findings.append(f"{hiding} (the declaration it hides is on the changed line {hidden}:{n['line']})")
            hiding = None
            continue
        m = DIAG.match(raw)
        if not m:
            continue
        hiding = None
        diag_path = os.path.realpath(m["path"])
        in_file = diag_path == os.path.realpath(full)
        on_changed = in_file and (wanted is None or int(m["line"]) in wanted)
        if m["kind"] == "fatal error":
            mm = MISSING.search(m["msg"])
            missing = mm.group(1) if mm else m["msg"]
            continue
        if m["kind"] == "error":
            (findings if on_changed or (deletion_only and in_file) else other_errors).append(f"{path}:{m['line']}: error: {m['msg']}")
            continue
        flag = m["flag"]
        if flag not in FLAG_TO_MSVC or not (on_changed or (in_file and flag in SHADOW_FLAGS and changed_of and wanted is not None)):
            continue
        if flag == "-Wshadow" and ("type alias" in m["msg"] or "typedef" in m["msg"]):
            continue  # MSVC has no counterpart: native_shader.cpp builds with a local hiding a namespace alias
        if flag == "-Wshadow-field" and "static " in source_line(full, int(m["line"])):
            continue  # a static member function has no object: MSVC built nx2_audio_services.h:464 with this
        text = f"{path}:{m['line']}: {FLAG_TO_MSVC[flag]} ({flag}): {m['msg']}"
        if not on_changed:
            hiding = text  # reported only if the note says the hidden declaration is a changed line
            continue
        if flag in CONVERSION_FLAGS and path.endswith(SOURCES) and not path.startswith(CONVERSION_TARGETS):
            info.append(text)
        else:
            findings.append(text)
    findings, info = list(dict.fromkeys(findings)), list(dict.fromkeys(info))
    if run.returncode != 0 and not (findings or other_errors or missing):
        # A driver error ("clang++: error: unknown argument"), a crash (negative code = signal) or output this parser
        # does not know: no verdict exists for the file, so it must not look checked.
        if run.returncode < 0:
            why = f"clang++ killed by signal {-run.returncode}"
        else:
            why = f"clang++ exited with {run.returncode}"
        first = next((l for l in out.splitlines() if l.strip()), "no output")
        return "failed", f"{why}, no recognized diagnostic, first stderr line: {first}", findings, info
    if missing:
        return "not checked" if not findings else "partial", f"missing {missing}", findings, info
    if other_errors:
        return "partial", f"{len(other_errors)} error(s) outside the changed lines, first: {other_errors[0]}", \
            findings, info
    return "checked", "", findings, info


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--include", required=True)
    ap.add_argument("base", help="base commit; changed lines are those of the working tree relative to it")
    ap.add_argument("--all-lines", action="store_true", help="report on every line of the files, not only changed")
    ap.add_argument("--verbose", action="store_true", help="also list the informational C4244 lines")
    ap.add_argument("files", nargs="*", help="limit to these paths (relative to the repository root)")
    a = ap.parse_args()

    files, untracked = changed_files(a.root, a.base)
    if a.files:
        files = [f for f in a.files]
    # .inc and friends are C++ that compiles only inside its includer; other files (CMake, docs, scripts) are out of scope.
    skipped = [f for f in files if f.endswith((".inc", ".ipp", ".tcc", ".def"))]
    ignored = [f for f in files if not f.endswith(SOURCES + HEADERS) and f not in skipped]
    files = [f for f in files if f.endswith(SOURCES + HEADERS) and os.path.exists(os.path.join(a.root, f))]

    line_cache = {}

    def changed_of(path):
        """Changed lines of any file of the change (None = all of them: --all-lines or a new file)."""
        if a.all_lines or path in untracked:
            return None
        if path not in line_cache:
            line_cache[path] = changed_lines(a.root, a.base, path)
        return line_cache[path]

    def job(path):
        wanted = None if (a.all_lines or path in untracked) else changed_lines(a.root, a.base, path)
        if wanted is not None and not wanted:
            # Deletion-only (or mode-only) change: compile it. A removed brace breaks lines that did not change.
            return path, check(a.root, a.include, path, wanted, deletion_only=True)
        return path, check(a.root, a.include, path, wanted, changed_of=changed_of)

    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 2) as pool:
        results = sorted(pool.map(job, files))

    def wanted_of(path):
        return None if (a.all_lines or path in untracked) else changed_lines(a.root, a.base, path)

    # Lexical rules (lexical.py): what a compile without Qt and without MSVC's name lookup cannot see. A crash of either
    # is a tool failure, never an empty result.
    lex = {"qt": {"roots": [], "scanned": 0, "findings": [], "notes": [], "failures": []},
           "tpl": {"examined": 0, "findings": [], "notes": [], "failures": []},
           "rtti": {"examined": 0, "findings": [], "notes": [], "failures": []}}
    try:
        lex["qt"] = lexical.qt_step(a.root, a.base, lambda p: changed_lines(a.root, a.base, p), a.all_lines)
        lex["tpl"] = lexical.template_step(lexical.Tree(a.root, None), files, wanted_of)
    except Exception as e:  # noqa: BLE001
        lex["tpl"]["failures"].append(f"[failed] lexical rules crashed: {type(e).__name__}: {e}")
    try:
        lex["rtti"] = lexical.rtti_step(lexical.Tree(a.root, None), files + skipped, wanted_of)
    except Exception as e:  # noqa: BLE001
        lex["rtti"]["failures"].append(f"[failed] RTTI rule crashed: {type(e).__name__}: {e}")

    counts = {"checked": 0, "partial": 0, "not checked": len(skipped), "failed": 0}
    total = 0
    infos = 0
    for path, (status, reason, findings, info) in results:
        counts[status] += 1
        total += len(findings)
        if status != "checked":
            print(f"[{status}] {path}: {reason}")
        elif reason:
            print(f"[checked] {path}: {reason}")
        for f in findings:
            print(f"FINDING {f}")
        infos += len(info)
        for f in info if a.verbose else []:
            print(f"info (C4244 is not an error in this target) {f}")
    for f in skipped:
        print(f"[not checked] {f}: compiles only inside its includer; check the includer")
    qt, tpl, rtti = lex["qt"], lex["tpl"], lex["rtti"]
    if qt["roots"]:
        print(f"msvc-check: Qt roots (CMakeLists.txt links Qt6::): {', '.join(qt['roots'])}")
    lex_failed = len(qt["failures"]) + len(tpl["failures"]) + len(rtti["failures"])
    lex_notchecked = sum(n.startswith("[not checked]") for n in qt["notes"] + tpl["notes"] + rtti["notes"])
    for line in qt["failures"] + tpl["failures"] + rtti["failures"] + qt["notes"] + tpl["notes"] + rtti["notes"]:
        print(line)
    for f in qt["findings"] + tpl["findings"] + rtti["findings"]:
        print(f"FINDING {f}")
    total += len(qt["findings"]) + len(tpl["findings"]) + len(rtti["findings"])
    print(f"msvc-check: {len(results) + len(skipped)} file(s): {counts['checked']} checked, {counts['partial']} "
          f"partial, {counts['not checked']} not checked, {counts['failed']} failed; {total} finding(s); {len(ignored)} non-C++ file(s) out of scope; {infos} informational C4244 line(s)"
          f"{'' if a.verbose or not infos else ' (--verbose lists them)'}; "
          f"lexical rules: {qt['scanned']} Qt-reachable file(s) scanned, {tpl['examined']} template definition(s) "
          f"examined, {rtti['examined']} file(s) scanned for RTTI, {lex_notchecked} not checked, {lex_failed} failed")
    if counts["failed"] or lex_failed:
        print(f"msvc-check: TOOL FAILURE in {counts['failed'] + lex_failed} file(s)/rule(s): no verdict, this is not a clean run", file=sys.stderr)
        return 3
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
