# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 26 (PD-1b, the helper thread of draw_sides=parallel, its job slot and its
back-only gate).

Mutates a COPY of src/video_core/draw_side_worker.h (the copy precedes src/ on the include path; the source is never
touched), builds src/tests/video_core/draw_side_worker.cpp against it and runs every [draw-side-worker] case alone through
the shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant; anything
else is exit 2.

Two requests served in the wrong order cannot be written as a mutant of the one-slot handoff without leaving the back
running a request whose storage is gone (a crash, not an assertion): the helper waits for each request. The order that can
break is the one against the back's own work (requests are served after the buffer side, in Join):
"request-served-out-of-order" serves them, and the whole job, inside Start, before the back's work."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("DRAW_SIDE_WORKER_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "draw-side-worker-mutants"))
HEADER = ROOT / "src/video_core/draw_side_worker.h"
TEST = ROOT / "src/tests/video_core/draw_side_worker.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "request-served-out-of-order": ("        if (sleeping.load(std::memory_order_seq_cst)) {\n            sequence.notify_one();\n        }\n",
                                    "        if (sleeping.load(std::memory_order_seq_cst)) {\n            sequence.notify_one();\n        }\n"
                                    "        try {\n            JobReport early;\n            Join(early);\n        } catch (...) {\n"
                                    "            job_exception = std::current_exception();\n        }\n"
                                    "        phase.store(Done, std::memory_order_release);\n"),
    "join-not-waiting": ("            if (now == Done) {\n                break;", "            if (now != Request) {\n                break;"),
    "job-exception-dropped": ("std::exchange(job_exception, nullptr)) {\n            std::rethrow_exception(failed);",
                              "std::exchange(job_exception, nullptr)) {\n            (void)failed;"),
    "request-exception-dropped": ("std::exchange(request_exception, nullptr)) {\n            std::rethrow_exception(failed);",
                                  "std::exchange(request_exception, nullptr)) {\n            (void)failed;"),
    # Through a volatile: the plain inversion lets the compiler prove a null worker on the posting path and fail the build
    # with -Werror (a build failure is never a kill).
    "gate-inverted": ("    return Detail::helper != nullptr;",
                      "    volatile bool inverted = true;\n    return inverted ? Detail::helper == nullptr : Detail::helper != nullptr;"),
    "request-kind-miscounted": ("            ++report.requests[static_cast<std::size_t>(request_kind)];",
                                "            ++report.requests[0];"),
    "helper-sleep-not-reported": ("            report.helper_slept = slept;", "            report.helper_slept = false;"),
    # The line of the report.
    "line-requests-not-added": ("            requests[kind] += job.requests[kind];", "            requests[kind] += 0 * job.requests[kind];"),
    "line-every-draw-with-requests": ("        draws_with_requests += asked != 0 ? 1 : 0;", "        draws_with_requests += asked != 0 ? 1 : 1;"),
    "line-take-keeps-counters": ("        const ParallelStats taken = *this;\n        *this = {};", "        const ParallelStats taken = *this;"),
    "line-serial-reasons-swapped": ("per_second(s.serial[0]) + \", texture spans probe \" +\n            per_second(s.serial[1])",
                                    "per_second(s.serial[1]) + \", texture spans probe \" +\n            per_second(s.serial[0])"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/draw_side_worker.h", TEST, "[draw-side-worker]", MUTATIONS,
                                 OUT, "draw-side-worker mutants", sys.argv[1:]))
