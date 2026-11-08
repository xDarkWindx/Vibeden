# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for inventory 7.7.5/7.7.7 (B2).

Mutates a COPY of src/video_core/staging_invalidate.h (the copy precedes src/ on the include path; the source is
never touched), builds src/tests/video_core/staging_invalidate.cpp against it and runs every [invalidate] case alone
through the shared Catch2 executor (tools/common/catch2_executor.py, the one the L4 runner uses). A mutant counts as
killed only by a normal CHECK/REQUIRE failure; signals, unexpected exceptions, empty selections and tool failures
are executor errors (exit 2), and a mutant nobody kills is a survivor (exit 1)."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
from catch2_executor import ExecutorError, case_spec, list_cases, run_case, run_controls  # noqa: E402

OUT = Path(os.environ.get("STAGING_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "staging-invalidate-mutants"))
HEADER = ROOT / "src/video_core/staging_invalidate.h"
TEST = ROOT / "src/tests/video_core/staging_invalidate.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The consumer goes back to looking at the pool (here: a probe the test fake counts).
    "search-pool": ("    case State::NonCoherent: {\n", "    case State::NonCoherent: {\n        api.ProbePool(descriptor.memory);\n"),
    "ignore-absolute-offset": ("    out.offset = facts.offset;\n", "    out.offset = 0;\n"),
    "no-clamp-to-object": ("    if (size > remaining) {", "    if (false && size > remaining) {"),
    "no-atom-rounding": ("    std::uint64_t size = (facts.size + atom - 1) / atom * atom;", "    std::uint64_t size = facts.size;"),
    "whole-block-size": ("    out.size = size;\n", "    out.size = facts.block_size;\n"),
    "absent-as-coherent": ("    case State::Absent:\n        break;\n", "    case State::Absent:\n        return;\n"),
    "ignore-vkresult": ("        if (result != 0) {", "        if (false && result != 0) {"),
}


def build(directory, header_text):
    (directory / "video_core").mkdir(parents=True, exist_ok=True)
    (directory / "video_core/staging_invalidate.h").write_text(header_text)
    binary = directory / "si"
    binary.unlink(missing_ok=True)
    with (directory / "build.log").open("w") as log:
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread", "-O1",
                        "-I", str(directory), "-I", str(ROOT / "src"), str(TEST), "-lCatch2Main", "-lCatch2",
                        "-o", str(binary)], check=True, stdout=log, stderr=subprocess.STDOUT)
    return binary


def exercise(binary, directory, protocol):
    env = dict(os.environ)
    killed = []
    names = list_cases(binary, "[invalidate]", env)
    for index, name in enumerate(names):
        try:
            outcome = run_case(binary, case_spec(name), env, directory / f"case-{index:02d}.log", protocol)
        except ExecutorError as error:
            raise ExecutorError(f"{name}: {error}") from error
        if outcome == "kill":
            killed.append(name)
    return len(names), killed


def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    protocol = run_controls(OUT / "executor-controls", dict(os.environ))
    if sys.argv[1:] == ["--controls"]:
        return 0
    source = HEADER.read_text()
    directory = OUT / "control"
    total, killed = exercise(build(directory, source), directory, protocol)
    print(f"== control (no mutation): {len(killed)}/{total} cases failed", flush=True)
    if killed:
        raise ExecutorError(f"control failed cases: {killed}")
    requested = set(sys.argv[1:])
    if requested - set(MUTATIONS):
        raise ExecutorError(f"unknown mutation: {requested - set(MUTATIONS)}")
    done = 0
    for name, (old, new) in MUTATIONS.items():
        if requested and name not in requested:
            continue
        if source.count(old) != 1:
            raise ExecutorError(f"{name}: pattern found {source.count(old)} times")
        directory = OUT / name
        total, killed = exercise(build(directory, source.replace(old, new)), directory, protocol)
        print(f"== {name}: {len(killed)}/{total} cases killed it (each alone)", flush=True)
        for case in killed:
            print(f"   FAIL  {case}", flush=True)
        if not killed:
            print(f"SURVIVED: {name}", file=sys.stderr, flush=True)
            return 1
        done += 1
    print(f"staging-invalidate mutants: {done} applied, compiled and killed", flush=True)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ExecutorError, subprocess.CalledProcessError) as error:
        # No completion line: an executor error is never a valid round.
        print(f"EXECUTOR ERROR: {error}", file=sys.stderr, flush=True)
        sys.exit(2)
