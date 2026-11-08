# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check of the native QMD scheduler cases (docs/test-suite-health.md T1.4) on the shared executor
(tools/common/header_mutants.py). native_qmd.h is a pure header, so native_semaphore.cpp builds alone. Only a normal
CHECK/REQUIRE failure kills a mutant; anything else is exit 2."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("QMD_MUTANTS_OUT", Path(os.environ.get("TMPDIR", "/tmp")) / "qmd-mutants"))
HEADER_REL = "video_core/native_qmd.h"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The old pruning of completed states at 4096 entries is back (no limit error, identities forgotten).
    "prune-back": ("            // Refuse before creating anything: no state, read or release for an address that cannot be remembered.\n            if (states.size() >= max_states && !states.contains(request.address)) return \"QMD history limit\";\n",
                   "            if (states.size() >= 4096 && !states.contains(request.address)) {\n                std::erase_if(states, [](const auto& entry) { return entry.second.completed && entry.second.deferred == 0; });\n            }\n"),
    # Action 2 reloads and reschedules like action 3.
    "action2-as-action3": ("if (request.action == 3 || !state.loaded) {", "if (true) {"),
    # The limit error comes after the state exists, so the refused address becomes a known one.
    "limit-after-create": ("            if (states.size() >= max_states && !states.contains(request.address)) return \"QMD history limit\";\n            auto& state = states[request.address];",
                           "            auto& state = states[request.address];\n            if (states.size() > max_states) return \"QMD history limit\";"),
    # A signal on a completed state is dropped instead of accumulating in deferred.
    "deferred-dropped": ("{ state.deferred += delta; continue; }", "{ state.deferred = 0; continue; }"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / HEADER_REL, HEADER_REL,
                                 ROOT / "src/tests/video_core/native_semaphore.cpp", "[native-gpu]", MUTATIONS, OUT,
                                 "qmd scheduler mutants", sys.argv[1:], warnings=["-Wall"]))
