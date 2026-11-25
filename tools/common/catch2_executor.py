# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Shared Catch2 executor for the mutation runners (tools/policy-harness, tools/frame-stats-harness).

A mutation counts as killed only by a normal CHECK/REQUIRE failure. Signals, unexpected exceptions,
FAIL(), empty selections, unreadable reports and tool failures are ExecutorError: never a kill, never a
pass. The classification, the Catch2 exit-protocol calibration and the controls live here once, so no
runner has a second implementation."""
import os
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET
sys.dont_write_bytecode = True

HERE = Path(__file__).resolve().parent
CONTROLS_SOURCE = HERE / "catch2_executor_controls.cpp"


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


def case_timeout(env=None):
    """Seconds one test case may run before it counts as hung (MUTANT_CASE_TIMEOUT_S in the case's environment, else
    the process's, default 120). A mutation can turn a wait into an endless one; without a limit the whole round hangs
    with no result."""
    value = (env if env is not None else os.environ).get("MUTANT_CASE_TIMEOUT_S", os.environ.get("MUTANT_CASE_TIMEOUT_S", "120"))
    try:
        seconds = float(value)
    except ValueError as error:
        raise ExecutorError(f"MUTANT_CASE_TIMEOUT_S={value!r} is not a number") from error
    if seconds <= 0:
        raise ExecutorError(f"MUTANT_CASE_TIMEOUT_S={value!r} must be positive")
    return seconds


def run_case(binary, spec, env, log, protocol):
    """Run one Catch2 selection (it must select exactly one test case) and classify it. A case still running after
    case_timeout() is killed and reported as an ExecutorError ("hung"): never a kill, never a pass."""
    timeout = case_timeout(env)
    try:
        result = subprocess.run([str(binary), spec, "--reporter", "xml"], env=env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
    except subprocess.TimeoutExpired as error:
        partial = error.stdout.decode(errors="replace") if isinstance(error.stdout, bytes) else (error.stdout or "")
        Path(log).write_text(partial + f"\n--- hung: no result within {timeout:g} s ---\n")
        raise ExecutorError(f"hung: no result within {timeout:g} s (MUTANT_CASE_TIMEOUT_S)") from error
    except OSError as error:
        raise ExecutorError(f"cannot run {binary}: {error}") from error
    Path(log).write_text(result.stdout + "\n--- stderr ---\n" + result.stderr)
    return classify(result.returncode, result.stdout, protocol)


def case_spec(name):
    return name.replace(",", r"\,")


def list_cases(binary, tag, env):
    """Test case names selected by `tag`; an empty or failing listing is an executor error."""
    try:
        result = subprocess.run([str(binary), tag, "--list-tests", "--verbosity", "quiet"], env=env,
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError as error:
        raise ExecutorError(f"cannot list {binary}: {error}") from error
    names = result.stdout.strip().splitlines()
    if result.returncode != 0 or not names:
        raise ExecutorError(f"listing {tag} failed or is empty (return code {result.returncode})")
    return names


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
    ("control hang", "error"),
]


def run_controls(directory, env):
    """Build and run the executor controls; returns the calibrated exit protocol."""
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=True)
    binary = directory / "ctl"
    binary.unlink(missing_ok=True)
    with (directory / "build.log").open("w") as log:
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O1",
                        str(CONTROLS_SOURCE), "-lCatch2Main", "-lCatch2", "-o", str(binary)],
                       check=True, stdout=log, stderr=subprocess.STDOUT)
    identity = subprocess.run([str(binary), "--libidentify"], check=True, text=True,
                              stdout=subprocess.PIPE).stdout.strip()
    print(f"== Catch2: {identity}", flush=True)
    samples = []
    for name in ("control false CHECK", "control two false CHECKs"):
        result = subprocess.run([str(binary), name, "--reporter", "xml"], env=env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        samples.append((result.returncode, result.stdout))
    codes = tuple(sample[0] for sample in samples)
    if codes == (42, 42):
        protocol = "fixed42"
    elif codes == (1, 2):
        protocol = "count"
    else:
        raise ExecutorError(f"unrecognized Catch2 assertion exit protocol: {codes}")
    # Calibration itself must be backed by complete single-case XML and false expressions.
    for code, xml in samples:
        if classify(code, xml, protocol) != "kill":
            raise ExecutorError("assertion protocol calibration failed")
    print(f"== assertion exit protocol: {protocol}, controls {codes}", flush=True)
    # Exercise both supported protocols and reject a Windows fatal status even with assertion XML.
    for synthetic, codes_to_test in (("fixed42", (42, 42)), ("count", (1, 2))):
        for code, (_, xml) in zip(codes_to_test, samples):
            if classify(code, xml, synthetic) != "kill":
                raise ExecutorError(f"synthetic {synthetic} control failed")
        try:
            classify(0xC0000005, samples[0][1], synthetic)
        except ExecutorError:
            pass
        else:
            raise ExecutorError("Windows fatal status accepted as a kill")
    print("== protocol controls: fixed42, count, Windows fatal status: passed", flush=True)
    for index, (name, expected) in enumerate(CONTROLS):
        try:
            # The hang control must end by the timeout, kept short so the controls stay fast.
            case_env = dict(env, MUTANT_CASE_TIMEOUT_S="2") if name == "control hang" else env
            got = run_case(binary, case_spec(name), case_env, directory / f"case-{index:02d}.log", protocol)
        except ExecutorError:
            got = "error"
        print(f"== control {name!r}: {got}", flush=True)
        if got != expected:
            raise ExecutorError(f"executor control failed: {name!r} classified {got}, expected {expected}")
    try:
        run_case(directory / "missing-binary", "x", env, directory / "missing.log", protocol)
    except ExecutorError:
        print("== control 'tool failure (binary missing)': error", flush=True)
    else:
        raise ExecutorError("executor control failed: a missing binary was accepted")
    print(f"executor controls: {len(CONTROLS) + 1} classified correctly", flush=True)
    return protocol
