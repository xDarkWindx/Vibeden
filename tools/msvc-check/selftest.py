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

print("msvc-check selftest:", "FAILED " + str(len(failures)) if failures else "all passed")
sys.exit(1 if failures else 0)
