# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutate copies; compile each; run every target alone; count only normal assertion failures as kills.

Signals, unexpected exceptions, empty selections and tool failures are executor errors (exit 2)."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
sys.dont_write_bytecode = True
from scenarios import clean_env

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = Path(os.environ.get("POLICY_MUTANTS_OUT", "/tmp/policy-mutants"))
MACHINE = "common/policy.h"
REGISTRY = "core/policy_registry.h"
LEAF = "core/held_write_policy.h"

# Regexes must match exactly once (or explicitly twice); changes live only in the scratch include tree.
MUTATIONS = [
    ("alias-over-policy", MACHINE, r"candidate\[i\]\.mode = m;", "candidate[i].mode = candidate[i].alias_valid ? result.selected[i].mode : m;"),
    ("default-over-alias", MACHINE, r"selected\.mode = \*mode;", "selected.mode = entry.default_mode;"),
    ("ignore-policy", MACHINE, r'result\.policy_raw = read\("EDEN_POLICY"\);', 'result.policy_raw = std::nullopt;'),
    ("ignore-alias", MACHINE, r'selected\.alias_raw = read\(entry.alias\);', 'selected.alias_raw = read("__IGNORED_ALIAS__");'),
    ("accept-unknown-name", MACHINE, r'errors.push_back\("unknown policy.*?\);', '(void)known;'),
    ("accept-unknown-mode", MACHINE, r'errors.push_back\("unknown mode.*?\);', '(void)mode;'),
    ("accept-repeated-name", MACHINE, r'errors.push_back\("repeated policy.*?\);', '(void)seen;'),
    ("accept-empty-item", MACHINE, r'errors.emplace_back\(\s*"empty item.*?\);', '(void)item;'),
    ("accept-trailing-comma", MACHINE, r'start <= raw.size\(\)', 'start < raw.size()'),
    ("accept-missing-equal", MACHINE, r'errors.push_back\("item.*?lacks.*?\);', '(void)item;'),
    ("partial-transaction", MACHINE, r'if \(!errors.empty\(\)\) \{\n        result.problems', 'if (!errors.empty()) {\n        result.selected = candidate;\n        result.problems'),
    ("bad-alias-resets-others", MACHINE, r'if \(!mode \|\| !constraints.empty\(\)\) \{', 'if (!mode || !constraints.empty()) {\n            for (size_t j = 0; j < entries.size(); ++j) { result.selected[j].mode = entries[j].default_mode; }'),
    ("ignore-requires", MACHINE, r'const auto constraints = ConstraintErrors\(entries, candidate\);', 'const std::vector<std::string> constraints;', 2),
    ("eager-requires", MACHINE, r'candidate\[i\]\.origin = Origin::Policy;', 'candidate[i].origin = Origin::Policy;\n                    const auto early = ConstraintErrors(entries, candidate);\n                    errors.insert(errors.end(), early.begin(), early.end());'),
    ("metadata-accept-invalid-defaults", MACHINE, r'errors = ConstraintErrors\(entries, defaults\);', 'errors.clear();'),
    ("ignore-Settings-at-start", REGISTRY, r'settings.gpu_accuracy', 'std::string{"High"}'),
    ("ignore-boundary", MACHINE, r'e.boundary != Boundary::Process', 'false'),
    ("grain-default-64", REGISTRY, r'kGrainModes,\s*0,', 'kGrainModes,\n     1,'),
    ("merge-default-off", REGISTRY, r'kMergeModes,\s*0,', 'kMergeModes,\n     1,'),
    ("reverse-grain-projection", REGISTRY, r'grain.mode == 0 \? DirtyGrain::B4 : DirtyGrain::B64', 'grain.mode == 0 ? DirtyGrain::B64 : DirtyGrain::B4'),
    ("permissive-merge", LEAF, r"if \(\(value\[0\].*?return \{true, true\};", "return {value[0] != '0', false};"),
    ("session-rereads", REGISTRY, r'static const Snapshot snapshot = Resolve\(ReadEnvironment\);', 'thread_local Snapshot snapshot; snapshot = Resolve(ReadEnvironment);'),
    ("session-private-per-TU", REGISTRY, r'\[\[nodiscard\]\] inline const Snapshot& Session\(\)', '[[nodiscard]] static const Snapshot& Session()'),
    ("wrong-effective-origin", MACHINE, r'Origin::Policy\s*\? "EDEN_POLICY"', 'Origin::Policy ? "default"'),
    ("wrong-classification", REGISTRY, r'"grain-4", "experimental"', '"grain-4", "compat"'),
    ("missing-mitigation-note", REGISTRY, r'HeldWriteGrainMitigationNote\(DirtyGrain::B4\)', '""'),
    ("error-as-info", MACHINE, r'\{Level::Error, "\[Policy\] EDEN_POLICY=', '{Level::Info, "[Policy] EDEN_POLICY='),
    ("omit-observed-variable", REGISTRY, r'"EDEN_FLUSH_DRAWS",', '"EDEN_OMITTED_FLUSH_DRAWS",'),
    ("change-legacy-line", LEAF, r'held_write_grain = ', 'held_write_grain: ', 4),
    ("alias-announced-as-policy", MACHINE, r'Origin::Alias \? std::string\{entry.alias\}', 'Origin::Alias ? std::string{"EDEN_POLICY"}'),
    ("hide-rejected-alias-error", REGISTRY, r'lines = snapshot.resolution.problems;', 'lines;'),
    ("grain-wrapper-old-getenv", "core/gpu_dirty_memory_manager.h", r'return Policy::Session\(\).held_write_grain;', 'static const HeldWriteGrain old = ResolveHeldWriteGrain(std::getenv("EDEN_DIRTY_GRAIN")); return old;'),
    ("grain-value-wrapper-old-getenv", "core/gpu_dirty_memory_manager.h", r'return SessionHeldWriteGrain\(\).grain;', 'return ResolveHeldWriteGrain(std::getenv("EDEN_DIRTY_GRAIN")).grain;'),
    ("default-manager-bypasses-registry", "core/gpu_dirty_memory_manager.h", r'GPUDirtyMemoryManager\{SessionDirtyGrain\(\), SessionDirtyStats\(\)\}', 'GPUDirtyMemoryManager{DirtyGrain::B4, SessionDirtyStats()}'),

    ("merge-wrapper-old-getenv", "video_core/held_write_merge.h", r'return Core::Policy::Session\(\).held_write_merge;', 'static const bool old = std::getenv("EDEN_HELD_WRITE_MERGE") == nullptr || std::getenv("EDEN_HELD_WRITE_MERGE")[0] != \'0\'; return old;'),

]


def compile_binary(directory):
    binary = directory / "ph"
    binary.unlink(missing_ok=True)
    command = [os.environ.get("CXX", "g++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-pthread", "-O1",
               "-I", str(directory), "-I", str(ROOT / "tools/list-diag-harness/stub"), "-I", str(ROOT / "src"),
               str(ROOT / "src/tests/common/policy.cpp"), str(ROOT / "src/tests/common/policy_session_peer.cpp"),
               "-lCatch2Main", "-lCatch2", "-o", str(binary)]
    with (directory / "build.log").open("w") as log:
        subprocess.run(command, check=True, stdout=log, stderr=subprocess.STDOUT)
    return binary


def targets(binary):
    listing = subprocess.run([str(binary), "[policy-pure]", "--list-tests", "--verbosity", "quiet"],
                             check=True, text=True, stdout=subprocess.PIPE).stdout.strip().splitlines()
    if not listing or any(not name.startswith("policy") for name in listing):
        raise RuntimeError("invalid pure test listing")
    result = [(name, name.replace(",", r"\,"), {}) for name in listing]
    result += [
        ("real Policy grain64 + merge off", "[policy-e2e]", {
            "EDEN_POLICY": "held_write_grain=legacy-64,held_write_merge=off",
            "POLICY_EXPECT_GRAIN": "64", "POLICY_EXPECT_MERGE": "0", "POLICY_EXPECT_ORIGIN": "3", "POLICY_EXPECT_ERRORS": "0"}),
        ("shared capture / D2 / two TUs", "[policy-capture]", {"EDEN_DIRTY_GRAIN": "64"}),
    ]
    return result


class ExecutorError(RuntimeError):
    """The executor cannot trust a result: never a kill, never a pass."""


def classify(returncode, stdout, protocol):
    """Return "pass" or "kill"; anything else is an ExecutorError.

    Only a normal assertion failure counts as a kill. The structured XML report is what tells a
    failed CHECK/REQUIRE from a signal, an unexpected exception or FAIL(): Catch2 prints the same
    "1 failed" summary for all of them, and a signal's return code is not portable (negative on
    POSIX, an NTSTATUS on Windows). The normal exit protocol is calibrated from one and two failed assertions.
    """
    try:
        root = ET.fromstring(stdout)
    except ET.ParseError as error:
        raise ExecutorError(f"unparseable report ({error}); return code {returncode}") from error
    cases = root.findall("TestCase")
    if len(cases) != 1:
        raise ExecutorError(f"selection ran {len(cases)} test cases, expected 1 (return code {returncode})")
    case = cases[0]
    for tag in ("FatalErrorCondition", "Exception", "Failure"):
        if case.find(f".//{tag}") is not None:
            raise ExecutorError(f"{tag} in {case.get('name')!r} (return code {returncode}): not an assertion failure")
    overall = case.find("OverallResult")
    totals = root.find("OverallResults")
    case_totals = root.find("OverallResultsCases")
    if overall is None or totals is None or case_totals is None:
        raise ExecutorError(f"incomplete report for {case.get('name')!r} (return code {returncode})")
    failed = [e for e in case.iter("Expression") if e.get("success") == "false"]
    if returncode == 0 and overall.get("success") == "true" and not failed and int(totals.get("successes")) > 0:
        return "pass"
    if (overall.get("success") == "false" and failed and int(case_totals.get("failures")) == 1
            and returncode == (42 if protocol == "fixed42" else min(255, int(totals.get("failures"))))):
        return "kill"
    raise ExecutorError(f"unclassifiable result for {case.get('name')!r}: return code {returncode}, "
                        f"{len(failed)} failed assertions, assertions passed {totals.get('successes')}")


def run_case(binary, spec, env, log):
    try:
        result = subprocess.run([str(binary), spec, "--reporter", "xml"], env=env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError as error:
        raise ExecutorError(f"cannot run {binary}: {error}") from error
    log.write_text(result.stdout + "\n--- stderr ---\n" + result.stderr)
    return classify(result.returncode, result.stdout, EXIT_PROTOCOL)


def exercise(binary, directory):
    failed = []
    cases = targets(binary)
    for index, (name, spec, inputs) in enumerate(cases):
        env = clean_env()
        env.update(inputs)
        try:
            outcome = run_case(binary, spec, env, directory / f"case-{index:02d}.log")
        except ExecutorError as error:
            raise ExecutorError(f"{name}: {error}") from error
        if outcome == "kill":
            failed.append(name)
    return len(cases), failed


CONTROLS = [
    ("control normal pass", "pass"),
    ("control false CHECK", "kill"),
    ("control false REQUIRE", "kill"),
    ("control two false CHECKs", "kill"),
    ("control signal without assertion", "error"),
    ("control failed CHECK then signal", "error"),
    ("control unexpected exception", "error"),
    ("control no assertions", "error"),
    ("control matching nothing", "error"),
]


EXIT_PROTOCOL = None


def controls():
    """The executor must classify known endings correctly before any mutation result is trusted."""
    directory = OUT / "controls"
    directory.mkdir(parents=True, exist_ok=True)
    binary = directory / "ctl"
    binary.unlink(missing_ok=True)
    with (directory / "build.log").open("w") as log:
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O1",
                        str(HERE / "executor_controls.cpp"), "-lCatch2Main", "-lCatch2", "-o", str(binary)],
                       check=True, stdout=log, stderr=subprocess.STDOUT)
    global EXIT_PROTOCOL
    identity = subprocess.run([str(binary), "--libidentify"], check=True, text=True,
                              stdout=subprocess.PIPE).stdout.strip()
    print(f"== Catch2: {identity}", flush=True)
    samples = []
    for name in ("control false CHECK", "control two false CHECKs"):
        result = subprocess.run([str(binary), name, "--reporter", "xml"], env=clean_env(), text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        samples.append((result.returncode, result.stdout))
    codes = tuple(sample[0] for sample in samples)
    if codes == (42, 42):
        EXIT_PROTOCOL = "fixed42"
    elif codes == (1, 2):
        EXIT_PROTOCOL = "count"
    else:
        raise ExecutorError(f"unrecognized Catch2 assertion exit protocol: {codes}")
    # Calibration itself must be backed by complete single-case XML and false expressions.
    for code, xml in samples:
        if classify(code, xml, EXIT_PROTOCOL) != "kill":
            raise ExecutorError("assertion protocol calibration failed")
    print(f"== assertion exit protocol: {EXIT_PROTOCOL}, controls {codes}", flush=True)
    # Exercise both supported protocols and reject a Windows fatal status even with assertion XML.
    for protocol, codes_to_test in (("fixed42", (42, 42)), ("count", (1, 2))):
        for code, (_, xml) in zip(codes_to_test, samples):
            if classify(code, xml, protocol) != "kill":
                raise ExecutorError(f"synthetic {protocol} control failed")
        try:
            classify(0xC0000005, samples[0][1], protocol)
        except ExecutorError:
            pass
        else:
            raise ExecutorError("Windows fatal status accepted as a kill")
    print("== protocol controls: fixed42, count, Windows fatal status: passed", flush=True)
    for index, (name, expected) in enumerate(CONTROLS):
        try:
            got = run_case(binary, name.replace(",", r"\,"), clean_env(), directory / f"case-{index:02d}.log")
        except ExecutorError:
            got = "error"
        print(f"== control {name!r}: {got}", flush=True)
        if got != expected:
            raise ExecutorError(f"executor control failed: {name!r} classified {got}, expected {expected}")
    try:
        run_case(directory / "missing-binary", "x", clean_env(), directory / "missing.log")
    except ExecutorError:
        print("== control 'tool failure (binary missing)': error", flush=True)
    else:
        raise ExecutorError("executor control failed: a missing binary was accepted")
    print(f"executor controls: {len(CONTROLS) + 1} classified correctly", flush=True)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    controls()
    if sys.argv[1:] == ["--controls"]:
        return
    baseline = OUT / "baseline"
    baseline.mkdir(exist_ok=True)
    total, failed = exercise(compile_binary(baseline), baseline)
    print(f"== baseline: {len(failed)}/{total} isolated cases failed", flush=True)
    if failed:
        raise RuntimeError(f"baseline failures: {failed}")
    report = []
    requested = set(sys.argv[1:])
    names = {item[0] for item in MUTATIONS}
    if requested - names:
        raise RuntimeError(f"unknown mutation: {requested - names}")
    for name, file, pattern, replacement, *expected_count in MUTATIONS:
        if requested and name not in requested:
            continue
        directory = OUT / name
        if directory.exists():
            shutil.rmtree(directory)
        directory.mkdir()
        source = (ROOT / "src" / file).read_text()
        changed, count = re.subn(pattern, lambda _: replacement, source, flags=re.S)
        expected = expected_count[0] if expected_count else 1
        if count != expected or source == changed:
            raise RuntimeError(f"{name}: mutation applied {count} times, expected {expected}")
        target = directory / file
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(changed)
        # Build/listing failures propagate and never count as kills.
        total, failed = exercise(compile_binary(directory), directory)
        print(f"== {name}: compiled; {len(failed)}/{total} cases killed it (each alone)", flush=True)
        for case in failed:
            print(f"   FAIL  {case}", flush=True)
        if not failed:
            raise RuntimeError(f"SURVIVED: {name}")
        report.append({"mutation": name, "cases_run": total, "killed_by": failed})
        (OUT / "results.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"policy mutants: {len(report)} applied, compiled and killed", flush=True)


if __name__ == "__main__":
    try:
        main()
    except (ExecutorError, subprocess.CalledProcessError, RuntimeError) as error:
        # No completion line is printed: an executor error is never a valid round.
        print(f"EXECUTOR ERROR: {error}", file=sys.stderr, flush=True)
        sys.exit(2)
