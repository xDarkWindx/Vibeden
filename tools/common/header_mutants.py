# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation runner for a pure header and its Catch2 file, on the shared executor (catch2_executor.py).

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched),
builds the test file against it and runs every case of `tag` alone. A mutant counts as killed only by a normal
CHECK/REQUIRE failure; signals, unexpected exceptions, empty selections and tool failures are executor errors
(exit 2), and a mutant nobody kills is a survivor (exit 1)."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from catch2_executor import ExecutorError, case_spec, list_cases, run_case, run_controls  # noqa: E402


DEFAULT_WARNINGS = ["-Wall", "-Wextra", "-Werror"]


def build(root, test, header_rel, directory, header_text, warnings, extra_includes=(), compile_args=(), link_args=()):
    target = directory / header_rel
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(header_text)
    binary = directory / "bin"
    binary.unlink(missing_ok=True)
    with (directory / "build.log").open("w") as log:
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", *warnings, "-pthread", *(compile_args or ["-O1"]),
                        "-I", str(directory), *[a for inc in extra_includes for a in ("-I", str(inc))], "-I", str(root / "src"), str(test), *link_args, "-lCatch2Main", "-lCatch2",
                        "-o", str(binary)], check=True, stdout=log, stderr=subprocess.STDOUT)
    return binary


def exercise(binary, directory, protocol, tag):
    env = dict(os.environ)
    killed = []
    names = list_cases(binary, tag, env)
    for index, name in enumerate(names):
        try:
            outcome = run_case(binary, case_spec(name), env, directory / f"case-{index:02d}.log", protocol)
        except ExecutorError as error:
            raise ExecutorError(f"{name}: {error}") from error
        if outcome == "kill":
            killed.append(name)
    return len(names), killed


def main(root, header, header_rel, test, tag, mutations, out, label, argv, warnings=None, extra_includes=(), compile_args=(), link_args=()):
    try:
        return _main(root, header, header_rel, test, tag, mutations, out, label, argv, warnings or DEFAULT_WARNINGS, extra_includes, compile_args, link_args)
    except (ExecutorError, subprocess.CalledProcessError) as error:
        # No completion line: an executor error is never a valid round.
        print(f"EXECUTOR ERROR: {error}", file=sys.stderr, flush=True)
        return 2


def _main(root, header, header_rel, test, tag, mutations, out, label, argv, warnings, extra_includes, compile_args, link_args):
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    protocol = run_controls(out / "executor-controls", dict(os.environ))
    if argv == ["--controls"]:
        return 0
    source = header.read_text()
    directory = out / "control"
    total, killed = exercise(build(root, test, header_rel, directory, source, warnings, extra_includes, compile_args, link_args), directory, protocol, tag)
    print(f"== control (no mutation): {len(killed)}/{total} cases failed", flush=True)
    if killed:
        raise ExecutorError(f"control failed cases: {killed}")
    requested = set(argv)
    if requested - set(mutations):
        raise ExecutorError(f"unknown mutation: {requested - set(mutations)}")
    done = 0
    for name, (old, new) in mutations.items():
        if requested and name not in requested:
            continue
        if source.count(old) != 1:
            raise ExecutorError(f"{name}: pattern found {source.count(old)} times")
        directory = out / name
        total, killed = exercise(build(root, test, header_rel, directory, source.replace(old, new), warnings, extra_includes, compile_args, link_args), directory,
                                 protocol, tag)
        print(f"== {name}: {len(killed)}/{total} cases killed it (each alone)", flush=True)
        for case in killed:
            print(f"   FAIL  {case}", flush=True)
        if not killed:
            print(f"SURVIVED: {name}", file=sys.stderr, flush=True)
            return 1
        done += 1
    print(f"{label}: {done} applied, compiled and killed", flush=True)
    return 0
