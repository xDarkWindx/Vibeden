# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for the sync operations' queue and its end at shutdown (docs/draw-path-plan.md 32.210):
src/video_core/sync_requests.h. Mutates a COPY of the header, builds src/tests/video_core/sync_requests.cpp against it
and runs every [sync-requests] case alone through the shared Catch2 executor (tools/common/header_mutants.py). Only a
normal CHECK/REQUIRE failure kills a mutant (a wait that does not end fails by assertion after the test's bound)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("SYNC_REQUESTS_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "sync-requests-mutants"))
HEADER = ROOT / "src/video_core/sync_requests.h"
TEST = ROOT / "src/tests/video_core/sync_requests.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "fire-and-forget-skips-fence": (
        "        (void)EnqueueLocked(std::move(request));",
        "        requests.emplace_back(std::move(request));\n        has_requests.store(true, std::memory_order_seq_cst);"),
    "fire-and-forget-reserves-after-stop": (
        "            request = nullptr;\n            ++abandoned;\n            return false;",
        "            request = nullptr;\n            ++last_fence;\n            ++abandoned;\n            return false;"),
    "push-no-flag": ("        has_requests.store(true, std::memory_order_seq_cst);", ""),
    "serve-flag-kept": ("        has_requests.store(false, std::memory_order_relaxed);", ""),
    "serve-runs-after-stop": ("            if (stopped) {\n                // Its captures",
                              "            if (false) {\n                // Its captures"),
    "serve-drop-no-fence": ("                ++dropped;\n            } else {",
                            "                ++dropped;\n                continue;\n            } else {"),
    "serve-drop-uncounted": ("        abandoned += dropped;", ""),
    "stop-no-notify": ("            stopped = true;\n        }\n        cv.notify_all();",
                       "            stopped = true;\n        }"),
    "wait-ignores-stop": ("            if (stopped) {\n                lock.unlock();",
                          "            if (false) {\n                lock.unlock();"),
    "wait-busy-returns": ("                cv.wait(lock, done);\n                return;", "                return;"),
    "wait-no-serve": ("                serve_now();\n", "                (void)serve_now;\n"),
    "wait-sleeps-through-stop": ("if (cv.wait_until(lock, deadline, [&] { return done() || stopped; })) {",
                                 "if (cv.wait_until(lock, deadline, [&] { return done(); })) {"),
    "slow-noted-each-time": ("                slow_noted = true;\n", ""),
    "slow-never": ("                on_slow(fence, current, std::chrono::steady_clock::now() - start);",
                   "                (void)current;\n                (void)on_slow;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/sync_requests.h", TEST, "[sync-requests]",
                                 MUTATIONS, OUT, "sync-requests mutants", sys.argv[1:]))
