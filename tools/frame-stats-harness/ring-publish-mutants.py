# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for the policy front_publish: the pure decision of src/video_core/ring_publish.h (when the split's
front publishes its ring words) and its counters.

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/video_core/ring_publish.cpp against it and runs every [ring-publish] case alone through the shared Catch2
executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant.

Left out on purpose: the orderings of the model's atomics (they are the test's, not the header's)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("RING_PUBLISH_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "ring-publish-mutants"))
HEADER = ROOT / "src/video_core/ring_publish.h"
TEST = ROOT / "src/tests/video_core/ring_publish.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "batch-strict": ("    if (unpublished >= publish_every) {", "    if (unpublished > publish_every) {"),
    "idle-ignored": ("    if (mode == Mode::BackIdle && unpublished >= AfterIdle && load_idle() == published) {",
                     "    if (false && mode == Mode::BackIdle && unpublished >= AfterIdle && load_idle() == published) {"),
    "idle-any-position": ("unpublished >= AfterIdle && load_idle() == published) {",
                          "unpublished >= AfterIdle && (load_idle(), true)) {"),
    "idle-threshold-one": ("    if (mode == Mode::BackIdle && unpublished >= AfterIdle &&",
                           "    if (mode == Mode::BackIdle && unpublished >= 1 &&"),
    "idle-in-batch": ("    if (mode == Mode::BackIdle && unpublished >= AfterIdle &&",
                      "    if ((mode == Mode::BackIdle || true) && unpublished >= AfterIdle &&"),
    "idle-load-first": ("    if (mode == Mode::BackIdle && unpublished >= AfterIdle && load_idle() == published) {",
                        "    if (load_idle() == published && mode == Mode::BackIdle && unpublished >= AfterIdle) {"),
    "checkfrom-ignores-mode": ("return mode == Mode::BackIdle && AfterIdle < publish_every ? AfterIdle : publish_every;",
                               "return (void)mode, AfterIdle < publish_every ? AfterIdle : publish_every;"),
    "checkfrom-larger": ("return mode == Mode::BackIdle && AfterIdle < publish_every ? AfterIdle : publish_every;",
                         "return mode == Mode::BackIdle ? AfterIdle : publish_every;"),
    "count-idle-as-batch": ("    auto& counter = cause == Cause::Batch      ? counters.batch\n                    : cause == Cause::BackIdle ? counters.back_idle",
                            "    auto& counter = cause == Cause::Batch      ? counters.batch\n                    : cause == Cause::BackIdle ? counters.batch"),
    "count-words-lost": ("    counters.words.fetch_add(words, std::memory_order_relaxed);", "    (void)words;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/ring_publish.h", TEST, "[ring-publish]", MUTATIONS,
                                 OUT, "ring-publish mutants", sys.argv[1:]))
