# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 32.30 item 1 (BC-U1, policy uniform_stream_reuse): the pure table of
src/video_core/buffer_cache/uniform_stream_reuse.h. Mutates a COPY of the header, builds
src/tests/video_core/uniform_stream_reuse.cpp against it and runs every [uniform-stream-reuse] case alone through the
shared Catch2 executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant.

Left out on purpose: ignoring `valid` in the lookup. With no Clear (AUD-D4) an entry is invalid only while it is empty
(size 0, which no bind asks for) or between a Miss and its Commit, and the caller always commits: equivalent."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("UNIFORM_STREAM_REUSE_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "uniform-stream-reuse-mutants"))
HEADER = ROOT / "src/video_core/buffer_cache/uniform_stream_reuse.h"
TEST = ROOT / "src/tests/video_core/uniform_stream_reuse.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "keep-ignores-tracking": ("if (!tracked || !has_sum || (slot.valid && !slot.tracked)) {",
                              "if ((void(tracked), !has_sum)) {"),
    "keep-ignores-epoch": ("if (slot.tick != epoch) {", "if ((void(epoch), false)) {"),
    "keep-ignores-generation": ("if (slot.dirty_gen_sum != dirty_gen_sum) {", "if ((void(dirty_gen_sum), false)) {"),
    "keep-ignores-bypass": ("direct_left[key] = BypassBinds;", "direct_left[key] = 0;"),
    "keep-verify-ignores-hash": ("if (saved == current) {", "if ((void(saved), void(current), true)) {"),

    "epoch-ignored": ("candidate->valid && candidate->tick == epoch && candidate->address", "candidate->valid && candidate->address"),
    "epoch-older-ok": ("candidate->tick == epoch &&", "candidate->tick <= epoch &&"),
    "bytes-not-compared": ("candidate->size == size &&\n                std::memcmp(candidate->data, current, size) == 0) {", "candidate->size == size && ((void)current, true)) {"),
    "bytes-compare-short": ("std::memcmp(candidate->data, current, size) == 0", "std::memcmp(candidate->data, current, size - 1) == 0"),
    "address-ignored": ("candidate->tick == epoch && candidate->address == address && candidate->size == size &&", "candidate->tick == epoch && candidate->size == size &&"),
    "size-ignored": ("candidate->address == address && candidate->size == size &&", "candidate->address == address && size > 0 &&"),
    "hit-keeps-streak": ("                miss_streak[index] = 0;\n                return {Verdict::Kind::Hit", "                return {Verdict::Kind::Hit"),
    "streak-limit-off-by-one": ("if (++miss_streak[index] >= MissStreakLimit) {", "if (++miss_streak[index] > MissStreakLimit) {"),
    "no-bypass": ("            direct = BypassBinds;", "            direct = 0;"),
    "bypass-short": ("            direct = BypassBinds;", "            direct = BypassBinds - 1;"),
    "bypass-no-reset": ("            if (--direct == 0) {\n                miss_streak[index] = 0; // evaluated again\n            }", "            --direct;"),
    "private-not-displaced": ("        if (entry.valid && entry.tick == epoch) {", "        if (false && entry.valid && entry.tick == epoch) {"),
    "displaced-any-epoch": ("        if (entry.valid && entry.tick == epoch) {", "        if (entry.valid) {"),
    "too-large-accepted": ("if (size == 0 || size > MaxBytes ||", "if (size == 0 ||"),
    "zero-accepted": ("if (size == 0 || size > MaxBytes ||", "if (size > MaxBytes ||"),
    "stage-unchecked": ("stage >= NumStages || slot >= NumSlots) {", "slot >= NumSlots) {"),
    "commit-tick-dropped": ("        entry.tick = epoch;\n", "        (void)epoch;\n"),
    "commit-ref-dropped": ("        entry.ref = ref;\n", "        (void)ref;\n"),
    "take-keeps": ("return {take(counters.hits),", "return {counters.hits.load(std::memory_order_relaxed),"),
    "line-saved-as-hits": ("<< rate(t.bytes_saved) << \"/s; verify", "<< rate(t.hits) << \"/s; verify"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/buffer_cache/uniform_stream_reuse.h", TEST,
                                 "[uniform-stream-reuse]", MUTATIONS, OUT, "uniform-stream-reuse mutants", sys.argv[1:]))
