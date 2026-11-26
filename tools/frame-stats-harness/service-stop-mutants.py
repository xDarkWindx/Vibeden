# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for the once-only stop and the service admission (docs/critical-path-study.md 10.14):
src/core/service_stop.h. Mutates a COPY of the header, builds src/tests/core/service_stop.cpp against it and runs every
[service-stop] case alone through the shared Catch2 executor (tools/common/header_mutants.py). Only a normal
CHECK/REQUIRE failure kills a mutant (a second stop that returns early fails by assertion after a bounded wait)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("SERVICE_STOP_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "service-stop-mutants"))
HEADER = ROOT / "src/core/service_stop.h"
TEST = ROOT / "src/tests/core/service_stop.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # Every call stops again (a second join of a joined thread, a second Wait on an auto-reset event that never comes).
    "run-every-time": ("        if (done) {\n            return false;\n        }\n        stop();",
                       "        stop();"),
    # The flag is claimed before the stop and outside the lock: a second caller returns while the first still joins.
    "claim-without-lock": ("        std::scoped_lock lock{mutex};\n        if (done) {\n            return false;\n        }\n"
                           "        stop();\n        done = true;",
                           "        if (done) {\n            return false;\n        }\n        done = true;\n        stop();"),
    "done-never-set": ("        stop();\n        done = true;\n", "        stop();\n"),
    "admit-when-closed": ("        if (closed) {\n            ++rejected;\n            return false;\n        }\n        return true;",
                          "        return true;"),
    "refusal-not-counted": ("            ++rejected;\n", ""),
    "open-keeps-count": ("        closed = false;\n        rejected = 0;", "        closed = false;"),
    "open-stays-closed": ("        closed = false;\n        rejected = 0;", "        rejected = 0;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "core/service_stop.h", TEST, "[service-stop]",
                                 MUTATIONS, OUT, "service-stop mutants", sys.argv[1:]))
