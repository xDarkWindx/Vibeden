# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for the timer thread's stop order (docs/draw-path-plan.md 32.213): src/core/timing_thread_stop.h.
Mutates a COPY of the header, builds src/tests/core/timing_thread_stop.cpp against it and runs every
[timing-thread-stop] case alone through the shared Catch2 executor (tools/common/header_mutants.py). Only a normal
CHECK/REQUIRE failure kills a mutant (a lost wake fails by assertion after the test loop's bound)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("TIMING_THREAD_STOP_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "timing-thread-stop-mutants"))
HEADER = ROOT / "src/core/timing_thread_stop.h"
TEST = ROOT / "src/tests/core/timing_thread_stop.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The order before the fix: wake first, then stop.
    "wake-before-stop": ("    thread.request_stop();\n    (events.Set(), ...);",
                         "    (events.Set(), ...);\n    thread.request_stop();"),
    "no-wake": ("    (events.Set(), ...);\n", "    ((void)events, ...);\n"),
    "set-when-not-joinable": ("    if (!thread.joinable()) {\n        return;",
                              "    if (!thread.joinable()) {\n        (events.Set(), ...);\n        return;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "core/timing_thread_stop.h", TEST, "[timing-thread-stop]",
                                 MUTATIONS, OUT, "timing-thread-stop mutants", sys.argv[1:]))
