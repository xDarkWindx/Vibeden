# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for PD2-E5-T1 (docs/draw-path-plan.md 32.13): the plan of deferred framebuffer removals,
src/video_core/texture_cache/pending_framebuffer_removals.h.

Mutates a COPY of the header (the copy precedes src/ on the include path; the source is never touched), builds
src/tests/video_core/pending_framebuffer_removals.cpp against it and runs every [pending-fb] case alone through the
shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant.

Not covered, by construction: the ORDER of the calls in texture_cache.h (GetFramebufferId, TickFrame, RemoveFramebuffers),
which no harness builds; the test's model repeats it."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("PENDING_FB_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "pending-fb-mutants"))
HEADER = ROOT / "src/video_core/texture_cache/pending_framebuffer_removals.h"
TEST = ROOT / "src/tests/video_core/pending_framebuffer_removals.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "defer-drops": ("        ids.push_back(id);", "        (void)id;"),
    "empty-flushes": ("        if (ids.empty()) {\n            return 0;\n        }\n        flush();",
                      "        flush();\n        if (ids.empty()) {\n            return 0;\n        }"),
    "empty-check-removed": ("        if (ids.empty()) {\n            return 0;\n        }\n", ""),
    "no-flush": ("        flush();\n        const", "        (void)flush;\n        const"),
    "flush-after": ("        flush();\n        const std::size_t count = ids.size();\n        for (const Id id : ids) {\n            sentence(id);\n        }",
                    "        const std::size_t count = ids.size();\n        for (const Id id : ids) {\n            sentence(id);\n        }\n        flush();"),
    "flush-per-id": ("        for (const Id id : ids) {\n            sentence(id);", "        for (const Id id : ids) {\n            flush();\n            sentence(id);"),
    "reverse-order": ("        for (const Id id : ids) {\n            sentence(id);\n        }", "        for (auto it = ids.rbegin(); it != ids.rend(); ++it) {\n            sentence(*it);\n        }"),
    "skip-last": ("        for (const Id id : ids) {\n            sentence(id);\n        }", "        for (std::size_t i = 0; i + 1 < ids.size(); ++i) {\n            sentence(ids[i]);\n        }"),
    "not-cleared": ("        ids.clear();\n        return count;", "        return count;"),
    "count-wrong": ("        const std::size_t count = ids.size();", "        const std::size_t count = ids.size() - 1;"),
    "empty-inverted": ("        return ids.empty();", "        return !ids.empty();"),
    "size-off": ("        return ids.size();", "        return ids.size() + 1;"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/texture_cache/pending_framebuffer_removals.h", TEST,
                                 "[pending-fb]", MUTATIONS, OUT, "pending-fb mutants", sys.argv[1:]))
