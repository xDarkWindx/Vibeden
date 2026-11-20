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
    # C3-E2: ExtractInlineQmdReleases (the front's reading of an inline QMD's releases; docs/draw-path-plan.md 32.20).
    "extract-version-ignored": ("    if ((qmd[18] & 0xff) != 0x30 || (qmd[4] & 0x100)) {\n        return out;",
                                "    if (false) {\n        return out;"),
    "extract-queue-ignored": ("    if ((qmd[18] & 0xff) != 0x30 || (qmd[4] & 0x100)) {\n        return out;",
                              "    if ((qmd[18] & 0xff) != 0x30) {\n        return out;"),
    "extract-deps-ignored": ("    if (((qmd[4] >> 14) & 0xffff) != 0 || (qmd[16] & 1)) {", "    if ((qmd[16] & 1)) {"),
    "extract-chain-ignored": ("    if (((qmd[4] >> 14) & 0xffff) != 0 || (qmd[16] & 1)) {", "    if (((qmd[4] >> 14) & 0xffff) != 0) {"),
    "extract-format-ignored": ("        if ((flags & (0x3bU << 24)) || (flags >> 30) != 1 || (add && (flags & (7U << 20)))) {\n            return out;",
                               "        if (false) {\n            return out;"),
    "extract-reserved-bits-ignored": ("if ((flags & (0x3bU << 24)) || (flags >> 30) != 1 || (add && (flags & (7U << 20)))) {\n            return out;",
                                      "if ((flags >> 30) != 1 || (add && (flags & (7U << 20)))) {\n            return out;"),
    "extract-width-ignored": ("if ((flags & (0x3bU << 24)) || (flags >> 30) != 1 || (add && (flags & (7U << 20)))) {\n            return out;",
                              "if ((flags & (0x3bU << 24)) || (add && (flags & (7U << 20)))) {\n            return out;"),
    "extract-add-type-ignored": ("if ((flags & (0x3bU << 24)) || (flags >> 30) != 1 || (add && (flags & (7U << 20)))) {\n            return out;",
                                 "if ((flags & (0x3bU << 24)) || (flags >> 30) != 1) {\n            return out;"),
    "extract-disabled-slot-taken": ("        if (!(flags & (1U << 23))) {\n            continue;", "        if (false) {\n            continue;"),
    "extract-add-flag-dropped": ("qmd[base + 2], add};", "qmd[base + 2], false};"),
    "extract-high-address-dropped": ("(NativeQmdScheduler::Address{flags & 0xff} << 32) | qmd[base], qmd[base + 2]", "qmd[base], qmd[base + 2]"),
    "extract-not-eligible": ("    out.eligible = true;", "    out.eligible = false;"),
}

if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, ROOT / "src" / HEADER_REL, HEADER_REL,
                                 ROOT / "src/tests/video_core/native_semaphore.cpp", "[native-gpu]", MUTATIONS, OUT,
                                 "qmd scheduler mutants", sys.argv[1:], warnings=["-Wall"]))
