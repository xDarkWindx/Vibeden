# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for Lote A (docs/architecture-plan.md 14, A6): the pure commit-limit wait of src/common/commit_wait.h.

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/common/commit_wait.cpp against it and runs every [commit-wait] case alone through the shared Catch2 executor
via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("COMMIT_WAIT_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "commit-wait-mutants"))
HEADER = ROOT / "src/common/commit_wait.h"
TEST = ROOT / "src/tests/common/commit_wait.cpp"

# Each pattern must occur exactly once in the header.
E = "return error == 1455 || error == 8 || error == 14 || error == 1450 || error == 1454;"
MUTATIONS = {
    "error-1455-dropped": (E, "return error == 8 || error == 14 || error == 1450 || error == 1454;"),
    "error-8-dropped": (E, "return error == 1455 || error == 14 || error == 1450 || error == 1454;"),
    "error-14-dropped": (E, "return error == 1455 || error == 8 || error == 1450 || error == 1454;"),
    "error-1450-dropped": (E, "return error == 1455 || error == 8 || error == 14 || error == 1454;"),
    "error-1454-dropped": (E, "return error == 1455 || error == 8 || error == 14 || error == 1450;"),
    "error-any-nonzero": (E, "return error != 0;"),
    "loop-success-not-cleared": ("            outcome.success = true;\n            outcome.error = 0;\n", "            outcome.success = false;\n            outcome.error = 0;\n"),
    "loop-retries-other-errors": ("if (!IsOutOfCommitError(error) || outcome.waited_ms >= MaxWaitMs) {", "if (outcome.waited_ms >= MaxWaitMs) {"),
    # (A loop that never gives up would be killed by the timeout, not by an assertion: it is not a valid mutant here.)
    "loop-gives-up-late": ("outcome.waited_ms >= MaxWaitMs) {\n            return outcome;", "outcome.waited_ms > MaxWaitMs) {\n            return outcome;"),
    "loop-gives-up-early": ("outcome.waited_ms >= MaxWaitMs) {\n            return outcome;", "outcome.waited_ms + RetryIntervalMs >= MaxWaitMs) {\n            return outcome;"),
    "loop-sleeps-nothing": ("        sleep_ms(RetryIntervalMs);\n", "        (void)sleep_ms;\n"),
    # (A loop whose wait is never counted would not end: killed by the timeout, not by an assertion; not a valid mutant.)
    "loop-wait-counted-double": ("        outcome.waited_ms += RetryIntervalMs;", "        outcome.waited_ms += 2 * RetryIntervalMs;"),
    "loop-error-lost": ("        outcome.error = error;\n        if (!IsOutOfCommitError", "        if (!IsOutOfCommitError"),
    "window-absent-room-retries": ("if (!commit_room || *commit_room > MaxRetryCommitRoom) {", "if (commit_room && *commit_room > MaxRetryCommitRoom) {"),
    "window-big-room-retries": ("if (!commit_room || *commit_room > MaxRetryCommitRoom) {", "if (!commit_room) {"),
    "window-room-bound-strict": ("*commit_room > MaxRetryCommitRoom) {", "*commit_room >= MaxRetryCommitRoom) {"),
    "window-never-gives-up": ("        if (now_ms - first_ms >= MaxWaitMs) {", "        if (false && now_ms - first_ms >= MaxWaitMs) {"),
    "window-gives-up-late": ("        if (now_ms - first_ms >= MaxWaitMs) {", "        if (now_ms - first_ms > MaxWaitMs) {"),
    "window-no-reset-after-giveup": ("            active = false; // the next incident gets a fresh window\n", ""),
    "window-gap-ignored": ("if (!active || now_ms < last_ms || now_ms - last_ms > WindowResetGapMs) {", "if (!active || now_ms < last_ms) {"),
    "window-gap-strict": ("now_ms - last_ms > WindowResetGapMs) {", "now_ms - last_ms >= WindowResetGapMs) {"),
    # Left out on purpose: dropping `now_ms < last_ms` is an equivalent mutant (the unsigned difference wraps to a huge
    # value, which also exceeds the gap); the explicit test is there so that the case does not work by accident.
    "window-last-not-updated": ("        last_ms = now_ms;\n        return Decision::Retry;", "        return Decision::Retry;"),
    "window-first-not-set": ("            first_ms = now_ms;\n            active = true;", "            active = true;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "common/commit_wait.h", TEST, "[commit-wait]", MUTATIONS, OUT,
                                 "commit-wait mutants", sys.argv[1:]))
