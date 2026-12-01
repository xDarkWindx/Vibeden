#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Sensitivity cases for check.py (MSVC-B1): a compiler failure never looks like a clean run.

Usage: python3 -I selftest.py [path/to/check.py]   (default: the check.py next to this file; exit 0 when all pass)
Fake `clang++` scripts stand in for a driver error, a crash and unparsed output; real clang covers the clean control and a
deletion-only change that removes a brace."""
import importlib.util
import os
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CHECK = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(HERE, "check.py")
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("check_under_test", CHECK)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

failures = []


def expect(name, ok, detail=""):
    print(("pass " if ok else "FAIL ") + name + (f"  [{detail}]" if detail and not ok else ""))
    if not ok:
        failures.append(name)


def fake_clang(directory, body):
    path = os.path.join(directory, "clang++")
    with open(path, "w") as f:
        f.write("#!/bin/sh\n" + body + "\n")
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)


with tempfile.TemporaryDirectory() as tmp:
    root = os.path.join(tmp, "repo")
    os.makedirs(os.path.join(root, "src"))
    with open(os.path.join(root, "src", "a.cpp"), "w") as f:
        f.write("int a() { return 1; }\n")
    old_path = os.environ["PATH"]
    cases = {
        "driver error (unknown argument, exit 1)": ("echo \"clang++: error: unknown argument: '-Wfoo'\" >&2; exit 1", "failed"),
        "killed by a signal, empty stderr": ("kill -SEGV $$", "failed"),
        "nonzero exit with unparsed output": ("echo 'something went wrong' >&2; exit 4", "failed"),
        "nonzero exit, no output at all": ("exit 1", "failed"),
        "clean control (exit 0)": ("exit 0", "checked"),
    }
    for name, (body, want) in cases.items():
        bindir = os.path.join(tmp, "bin-" + str(abs(hash(name))))
        os.makedirs(bindir)
        fake_clang(bindir, body)
        os.environ["PATH"] = bindir + os.pathsep + old_path
        try:
            status, reason, findings, _ = mod.check(root, tmp, "src/a.cpp", {1})
        finally:
            os.environ["PATH"] = old_path
        expect(f"{name} -> {want}", status == want and not (want == "failed" and findings), f"got {status}: {reason}")

    # A recognized error on a changed line stays a finding (not a tool failure).
    bindir = os.path.join(tmp, "bin-diag")
    os.makedirs(bindir)
    fake_clang(bindir, f"echo '{os.path.join(root, 'src', 'a.cpp')}:1:5: error: boom' >&2; exit 1")
    os.environ["PATH"] = bindir + os.pathsep + old_path
    try:
        status, _, findings, _ = mod.check(root, tmp, "src/a.cpp", {1})
    finally:
        os.environ["PATH"] = old_path
    expect("recognized error on a changed line -> finding", status == "checked" and len(findings) == 1)

    # Whole run through main(): a failure exits 3, not 0.
    bindir = os.path.join(tmp, "bin-run")
    os.makedirs(bindir)
    fake_clang(bindir, "kill -SEGV $$")
    subprocess.run(["git", "init", "-q", root], check=True)
    subprocess.run(["git", "-C", root, "add", "-A"], check=True)
    subprocess.run(["git", "-C", root, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "base"], check=True)
    with open(os.path.join(root, "src", "a.cpp"), "a") as f:
        f.write("int b() { return 2; }\n")
    run = subprocess.run([sys.executable, "-I", CHECK, "--root", root, "--include", tmp, "HEAD"], capture_output=True,
                         text=True, env={**os.environ, "PATH": bindir + os.pathsep + old_path})
    expect("run with a crashing compiler exits 3 and says failed", run.returncode == 3 and "1 failed" in run.stdout,
           f"rc={run.returncode} out={run.stdout!r}")

    # Real clang: clean control through main(), then a deletion-only change that removes a brace.
    if subprocess.run(["which", "clang++"], capture_output=True).returncode == 0:
        run = subprocess.run([sys.executable, "-I", CHECK, "--root", root, "--include", tmp, "HEAD"], capture_output=True,
                             text=True)
        expect("real clang, clean change -> exit 0, 1 checked", run.returncode == 0 and "1 checked" in run.stdout,
               f"rc={run.returncode} out={run.stdout!r}")
        with open(os.path.join(root, "src", "a.cpp"), "w") as f:
            f.write("int a() { return 1; }\nint b() {\n  return 2;\n}\nint c() { return 3; }\n")
        subprocess.run(["git", "-C", root, "add", "-A"], check=True)
        subprocess.run(["git", "-C", root, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "more"], check=True)
        with open(os.path.join(root, "src", "a.cpp"), "w") as f:  # the closing brace of b() is removed: deletion only
            f.write("int a() { return 1; }\nint b() {\n  return 2;\nint c() { return 3; }\n")
        run = subprocess.run([sys.executable, "-I", CHECK, "--root", root, "--include", tmp, "HEAD"], capture_output=True,
                             text=True)
        expect("deletion-only removed brace -> a finding, exit 1", run.returncode == 1 and "FINDING" in run.stdout,
               f"rc={run.returncode} out={run.stdout!r}")
    else:
        expect("real clang available", False, "clang++ not found")


# ---- A shadow that a changed line causes on an unchanged line (commit 7446e295 added the member render_marks to a header;
# the local of that name in vk_rasterizer.cpp, from an older commit, became C4458 on a line the diff did not touch).
if subprocess.run(["which", "clang++"], capture_output=True).returncode == 0:
    SHADOW_BASE = {"src/s/h.h": "struct S { void f(); };\n",
                   "src/s/c.cpp": '#include "s/h.h"\nvoid S::f() {\n    int count = 0;\n    (void)count;\n}\n'}

    def shadow_case(name, work_files, rc, present=(), absent=(), base=SHADOW_BASE):
        repo = os.path.join(tmp, "shadow-" + str(abs(hash(name))))
        subprocess.run(["git", "init", "-q", repo], check=True)

        def put(files):
            for path, text in files.items():
                os.makedirs(os.path.dirname(os.path.join(repo, path)), exist_ok=True)
                with open(os.path.join(repo, path), "w") as f:
                    f.write(text)
        put(base)
        subprocess.run(["git", "-C", repo, "add", "-A"], check=True)
        subprocess.run(["git", "-C", repo, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "base"], check=True)
        put(work_files)
        run = subprocess.run([sys.executable, "-I", CHECK, "--root", repo, "--include", tmp, "HEAD"], capture_output=True,
                             text=True)
        ok = run.returncode == rc and all(x in run.stdout for x in present) and not any(x in run.stdout for x in absent)
        expect(name, ok, f"rc={run.returncode} out={run.stdout!r}")

    NEW_HEADER = "struct S { void f(); int count; };\n"
    TOUCHED_CPP = SHADOW_BASE["src/s/c.cpp"] + "int unrelated;\n"
    # Fails without the fix: the warning lands on c.cpp:3, an unchanged line, and was dropped (exit 0, no finding).
    shadow_case("shadow: a member added in a header hides an unchanged local of the changed .cpp -> finding",
                {"src/s/h.h": NEW_HEADER, "src/s/c.cpp": TOUCHED_CPP}, 1,
                ["FINDING src/s/c.cpp:3: C4456/C4457/C4458/C4459 (-Wshadow): declaration shadows a field",
                 "the declaration it hides is on the changed line src/s/h.h:1"])
    # Not this change's problem: member and local both at the base, the .cpp touched elsewhere (an old shadow stays quiet).
    shadow_case("shadow: member and local both at the base, the .cpp touched elsewhere -> none",
                {"src/s/c.cpp": TOUCHED_CPP}, 0, ["0 finding(s)"], ["FINDING"],
                base={**SHADOW_BASE, "src/s/h.h": NEW_HEADER})

# ---- Lexical rules (lexical.py): each case builds its own repository; a fake clang that accepts everything isolates them.
QT_CMAKE = "target_link_libraries(yuzu PRIVATE Qt6::Widgets)\n"
TPL_CLASS = "struct Rast {\n    void Draw(int a);\n    int Body;\n    template <typename T> void InClass(T&& t);\n};\n"
LEX_COUNTER = [0]


def lex_case(name, base_files, work_files, rc, present=(), absent=(), links=None):
    """Commit base_files, apply work_files (a None value deletes), run main(); check the exit code and output."""
    LEX_COUNTER[0] += 1
    repo = os.path.join(tmp, f"lex{LEX_COUNTER[0]}")
    bindir = os.path.join(tmp, f"lexbin{LEX_COUNTER[0]}")
    os.makedirs(bindir)
    fake_clang(bindir, "exit 0")
    subprocess.run(["git", "init", "-q", repo], check=True)

    def put(files):
        for path, text in files.items():
            full = os.path.join(repo, path)
            if text is None:
                os.unlink(full)
                continue
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, "w") as f:
                f.write(text)
    put(base_files)
    subprocess.run(["git", "-C", repo, "add", "-A"], check=True)
    subprocess.run(["git", "-C", repo, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "base"], check=True)
    put(work_files)
    for link, target in (links or {}).items():
        os.symlink(target, os.path.join(repo, link))
    run = subprocess.run([sys.executable, "-I", CHECK, "--root", repo, "--include", tmp, "HEAD"], capture_output=True,
                         text=True, env={**os.environ, "PATH": bindir + os.pathsep + old_path})
    ok = run.returncode == rc and all(x in run.stdout for x in present) and not any(x in run.stdout for x in absent)
    expect(name, ok, f"rc={run.returncode} out={run.stdout!r}")


QT_BASE = {"src/yuzu/CMakeLists.txt": QT_CMAKE, "src/yuzu/main.cpp": '#include "common/h.h"\n',
           "src/common/h.h": "int x;\n", "src/other/o.h": "int y;\n"}
lex_case("Qt: changed line `int slots;` in a reachable header -> finding", QT_BASE,
         {"src/common/h.h": "int x;\nint slots;\n"}, 1, ["FINDING src/common/h.h:2: Qt keyword macro 'slots'",
                                                         "reached from src/yuzu/main.cpp"])
lex_case("Qt: the same in a header no root reaches -> none", QT_BASE, {"src/other/o.h": "int y;\nint slots;\n"}, 0,
         ["0 finding(s)"], ["Qt keyword"])
lex_case("Qt: angle-bracket project include is followed", {**QT_BASE, "src/yuzu/main.cpp": "#include <common/h.h>\n"},
         {"src/common/h.h": "int x;\nint slots;\n"}, 1, ["Qt keyword macro 'slots'"])
lex_case("Qt: a new include makes an unchanged header with emit(x) reachable -> finding on it",
         {**QT_BASE, "src/yuzu/main.cpp": "int m;\n", "src/common/mid.h": '#include "leaf.h"\n',
          "src/common/leaf.h": "bool f() { return !emit(1); }\n"},
         {"src/yuzu/main.cpp": '#include "common/mid.h"\n'}, 1,
         ["FINDING src/common/leaf.h:1: Qt keyword macro 'emit'", "via src/common/mid.h"])
lex_case("Qt: the words in a comment, a string and a raw string -> none", QT_BASE,
         {"src/common/h.h": 'int x;\n// emit signals\n/* slots\n foreach */\nconst char* a = "forever emit";\n'
                            'const char* b = R"x(slots\nsignals)x";\n'}, 0, ["0 finding(s)"], ["Qt keyword"])
lex_case("Qt: a file inside a Qt root using emit -> none", QT_BASE, {"src/yuzu/main.cpp": '#include "common/h.h"\nvoid g() { emit f(); }\n'},
         0, ["0 finding(s)"], ["Qt keyword"])
lex_case("Qt: an old hit on an unchanged line of a file reachable at base -> a count, not a finding",
         {**QT_BASE, "src/common/h.h": "int slots;\n"}, {"src/common/h.h": "int slots;\nint z;\n"}, 0,
         ["1 hit(s) already present"], ["FINDING"])
lex_case("Qt: an unreadable reachable file -> failed, exit 3", QT_BASE,
         {"src/yuzu/main.cpp": '#include "common/h.h"\n#include "common/bad.h"\n'}, 3,
         ["[failed] src/common/bad.h", "1 failed"],
         links={"src/common/bad.h": os.path.join(tmp, "does-not-exist")})

TPL_BASE = {"src/yuzu/CMakeLists.txt": QT_CMAKE, "src/v/r.h": TPL_CLASS, "src/v/r.cpp": '#include "v/r.h"\n'}
TPL_HEAD = '#include "v/r.h"\n'
lex_case("template: the 9f23055 shape (member Draw hides parameter Draw) -> finding", TPL_BASE,
         {"src/v/r.cpp": TPL_HEAD + "template <typename Draw>\nvoid Rast::LendDraw(Draw&& draw) {}\n"}, 1,
         ["FINDING src/v/r.cpp:3: template parameter 'Draw' is hidden by member Rast::Draw"])
lex_case("template: a data member of that name hides it too", TPL_BASE,
         {"src/v/r.cpp": TPL_HEAD + "template <class Body>\nvoid Rast::Lend(Body&& b) {}\n"}, 1,
         ["template parameter 'Body' is hidden by member Rast::Body"])
lex_case("template: the parameter renamed -> none", TPL_BASE,
         {"src/v/r.cpp": TPL_HEAD + "template <typename Fn>\nvoid Rast::LendDraw(Fn&& draw) {}\n"}, 0,
         ["0 finding(s)", "1 template definition(s) examined"], ["FINDING"])
lex_case("template: an in-class member template with that name -> none (only out-of-class definitions)",
         {**TPL_BASE, "src/v/r.h": TPL_CLASS.replace("};", "};\n")},
         {"src/v/r.h": TPL_CLASS.replace("int Body;", "").replace("template <typename T> void InClass(T&& t);",
                                                                     "template <typename Draw> void In(Draw&& d) { Draw x; }")},
         0, ["0 finding(s)", "0 template definition(s)"], ["FINDING"])
lex_case("template: the class body is not found -> a `not checked` line, not a silent pass", TPL_BASE,
         {"src/v/r.cpp": TPL_HEAD + "template <typename T>\nvoid Missing::F(T&& t) {}\n"}, 0,
         ["[not checked] src/v/r.cpp:3: template definition Missing::F", "1 not checked"], ["FINDING"])
lex_case("template: only changed lines count (an old definition is not re-reported)",
         {**TPL_BASE, "src/v/r.cpp": TPL_HEAD + "template <typename Draw>\nvoid Rast::LendDraw(Draw&& draw) {}\n"},
         {"src/v/r.cpp": TPL_HEAD + "template <typename Draw>\nvoid Rast::LendDraw(Draw&& draw) {}\nint z;\n"}, 0,
         ["0 finding(s)"], ["FINDING"])

# RTTI rule (the build has /GR- and -fno-rtti; the N2 `dynamic_cast<const Maxwell3D*>` aborted the FE at run time).
RTTI_BASE = {"src/yuzu/CMakeLists.txt": QT_CMAKE, "src/v/e.cpp": "int e;\n", "src/v/e.h": "int h;\n",
             "src/yuzu/q.cpp": "int q;\n", "src/v/old.cpp": "struct B { virtual ~B(); };\nint* o(B* b) { return dynamic_cast<int*>(b); }\n"}
lex_case("RTTI: dynamic_cast on a changed line of a .cpp outside src/yuzu -> finding",
         RTTI_BASE, {"src/v/e.cpp": "int e;\nint* f(struct B* b) { return dynamic_cast<int*>(b); }\n"}, 1,
         ["FINDING src/v/e.cpp:2: 'dynamic_cast' needs RTTI"])
lex_case("RTTI: typeid on a changed line of a header -> finding", RTTI_BASE,
         {"src/v/e.h": "int h;\nconst void* t = &typeid(int);\n"}, 1, ["FINDING src/v/e.h:2: 'typeid' needs RTTI"])
lex_case("RTTI: the words in a comment, a string and as part of a longer name -> none", RTTI_BASE,
         {"src/v/e.cpp": 'int e;\n// dynamic_cast typeid\nconst char* s = "typeid(x)";\nint my_typeid = 0;\nint dynamic_cast_count;\n'}, 0,
         ["0 finding(s)"], ["FINDING"])
lex_case("RTTI: a use under src/yuzu (Qt frontend) -> none", RTTI_BASE,
         {"src/yuzu/q.cpp": "int q;\nint* f(struct B* b) { return dynamic_cast<int*>(b); }\n"}, 0, ["0 finding(s)"], ["FINDING"])
lex_case("RTTI: an old use on an unchanged line of a file touched elsewhere -> none (changed lines only)", RTTI_BASE,
         {"src/v/old.cpp": RTTI_BASE["src/v/old.cpp"] + "int z;\n"}, 0, ["0 finding(s)"], ["FINDING"])
lex_case("RTTI: a changed line that keeps the old dynamic_cast -> finding", RTTI_BASE,
         {"src/v/old.cpp": RTTI_BASE["src/v/old.cpp"].replace("int* o(", "int* o2(")}, 1,
         ["FINDING src/v/old.cpp:2: 'dynamic_cast' needs RTTI"])

print("msvc-check selftest:", "FAILED " + str(len(failures)) if failures else "all passed")
sys.exit(1 if failures else 0)
