# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for inventory 7.8 step 1 (video_core/composite_owner.h) on the shared executor
(tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("COMPOSITE_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "composite-owner-mutants"))

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # No comparison with the owner: a foreign thread looks like the owner.
    "no-comparison": ("        } else if (out.owner != out.current) {", "        } else if (false) {"),
    # The warning is offered every time, not once per session.
    "warn-every-time": ("            out.first = !warned_off_owner_.exchange(true, std::memory_order_relaxed);", "            out.first = true;"),
    # A missing owner is treated as a match instead of being counted apart.
    "no-owner-as-equal": ("            out.verdict = Verdict::NoOwner;\n            out.first = !warned_no_owner_.exchange(true, std::memory_order_relaxed);\n            no_owner_.fetch_add(1, std::memory_order_relaxed);\n", ""),
    # The owner is fixed by the first TickWork thread and never moves (split toggle).
    "owner-never-moves": ("        owner_.store(CurrentThreadToken(), std::memory_order_release);", "        std::uint64_t none = 0;\n        owner_.compare_exchange_strong(none, CurrentThreadToken(), std::memory_order_release);"),
    # The off-owner counter is not incremented.
    "no-count": ("            off_owner_.fetch_add(1, std::memory_order_relaxed);\n", ""),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, ROOT / "src/video_core/composite_owner.h", "video_core/composite_owner.h",
                                 ROOT / "src/tests/video_core/composite_owner.cpp", "[composite-owner]", MUTATIONS,
                                 OUT, "composite-owner mutants", sys.argv[1:]))
