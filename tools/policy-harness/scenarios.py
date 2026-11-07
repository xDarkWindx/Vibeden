# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Controlled processes: no session-mutating case shares a process with another case."""
import os
import re
import subprocess
import sys


def clean_env():
    return {k: v for k, v in os.environ.items()
            if k not in ("EDEN_POLICY", "EDEN_DIRTY_GRAIN", "EDEN_HELD_WRITE_MERGE")
            and not k.startswith("POLICY_EXPECT_")}


def run(binary, spec, expected, additions=None, args=()):
    env = clean_env()
    env.update(additions or {})
    command = [binary, spec, "--reporter", "compact", *args]
    result = subprocess.run(command, env=env, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    print(result.stdout, end="", flush=True)
    # Catch2 reports a failed selection as well; never accept zero cases or only the exit status.
    counts = re.findall(r"All tests passed \(\d+ assertions? in (\d+) test cases?\)", result.stdout)
    if result.returncode or counts != [str(expected)]:
        raise RuntimeError(f"failed selection/count: {command}, expected {expected}, got {counts}, exit {result.returncode}")


# label, input, literal grain bytes, merge, grain origin (Default/Alias/InvalidAlias/Policy), errors
SCENARIOS = [
    ("default", {}, 4, 1, 0, 0),
    ("alias64", {"EDEN_DIRTY_GRAIN": "64"}, 64, 1, 1, 0),
    ("policy64", {"EDEN_POLICY": "held_write_grain=legacy-64"}, 64, 1, 3, 0),
    ("invalid8", {"EDEN_DIRTY_GRAIN": "8"}, 4, 1, 2, 1),
    ("alias merge off", {"EDEN_HELD_WRITE_MERGE": "0"}, 4, 0, 0, 0),
    ("Policy merge off", {"EDEN_POLICY": "held_write_merge=off"}, 4, 0, 0, 0),
    ("conflict", {"EDEN_DIRTY_GRAIN": "64", "EDEN_POLICY": "held_write_grain=grain-4"}, 4, 1, 3, 0),
    ("agreement", {"EDEN_DIRTY_GRAIN": "4", "EDEN_POLICY": "held_write_grain=grain-4"}, 4, 1, 3, 0),
    ("invalid alias independent", {"EDEN_DIRTY_GRAIN": "8", "EDEN_HELD_WRITE_MERGE": "0"}, 4, 0, 2, 1),
    ("transaction rollback", {"EDEN_DIRTY_GRAIN": "64", "EDEN_POLICY": "held_write_grain=grain-8,held_write_merge=off"}, 64, 1, 1, 1),
    ("bad alias grain override", {"EDEN_DIRTY_GRAIN": "8", "EDEN_POLICY": "held_write_grain=legacy-64"}, 64, 1, 3, 1),
    ("bad alias merge override", {"EDEN_HELD_WRITE_MERGE": "00", "EDEN_POLICY": "held_write_merge=off"}, 4, 0, 0, 1),
    ("invalid merge independent", {"EDEN_DIRTY_GRAIN": "64", "EDEN_HELD_WRITE_MERGE": "00"}, 64, 1, 1, 1),
    ("D1 empty", {"EDEN_HELD_WRITE_MERGE": ""}, 4, 1, 0, 1),
    ("invalid Policy", {"EDEN_POLICY": "held_write_grain=grain-8"}, 4, 1, 0, 1),
]


def main():
    for binary in sys.argv[1:]:
        listing = subprocess.run([binary, "[policy-pure]", "--list-tests", "--verbosity", "quiet"],
                                 check=True, text=True, stdout=subprocess.PIPE).stdout
        count = len(listing.strip().splitlines())
        if count < 1:
            raise RuntimeError("empty pure selection")
        for args in [(), ("--order", "rand", "--rng-seed", "11"), ("--order", "rand", "--rng-seed", "12")]:
            print(f"== {binary}: pure {args or 'declared'} ({count} cases)", flush=True)
            run(binary, "[policy-pure]", count, args=args)
    # Each external environment is a new process; integrated Windows tests use the same file/specs.
    for label, inputs, grain, merge, origin, errors in SCENARIOS:
        print(f"== real environment: {label} (1 case)", flush=True)
        additions = dict(inputs, POLICY_EXPECT_GRAIN=str(grain), POLICY_EXPECT_MERGE=str(merge),
                         POLICY_EXPECT_ORIGIN=str(origin), POLICY_EXPECT_ERRORS=str(errors))
        run(sys.argv[1], "[policy-e2e]", 1, additions)
    print("== process snapshot / two TUs / D2 (1 case)", flush=True)
    run(sys.argv[1], "[policy-capture]", 1, {"EDEN_DIRTY_GRAIN": "64"})
    print("policy-harness: all selections and counts passed", flush=True)


if __name__ == "__main__":
    main()
