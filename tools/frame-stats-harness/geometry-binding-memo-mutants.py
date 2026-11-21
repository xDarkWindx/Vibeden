# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 32.30 item 2 (BC-G1, policy geometry_bind_memo): the pure memos of
src/video_core/buffer_cache/geometry_binding_memo.h. Mutates a COPY of the header, builds
src/tests/video_core/geometry_binding_memo.cpp against it and runs every [geometry-memo] case alone through the
shared Catch2 executor (tools/common/header_mutants.py). Only a normal CHECK/REQUIRE failure kills a mutant."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("GEOMETRY_BINDING_MEMO_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "geometry-binding-memo-mutants"))
HEADER = ROOT / "src/video_core/buffer_cache/geometry_binding_memo.h"
TEST = ROOT / "src/tests/video_core/geometry_binding_memo.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    "update-key-ignored": ("return entry.valid && entry.key == key ? &entry.binding : nullptr;", "return entry.valid && ((void)key, true) ? &entry.binding : nullptr;"),
    "update-valid-ignored": ("return entry.valid && entry.key == key ? &entry.binding : nullptr;", "return entry.key == key ? &entry.binding : nullptr;"),
    "update-clear-keeps": ("        for (Entry& entry : entries) {\n            entry.valid = false;\n        }", "        (void)entries;"),
    "stable-ignores-move": ("    return MapGeneration::Stable(before) && after == before;", "    return MapGeneration::Stable(before) && ((void)after, true);"),
    "stable-accepts-in-progress": ("    return MapGeneration::Stable(before) && after == before;", "    return after == before;"),
    "storage-clean-no-bound": ("        return slot < N && valid[slot] && keys[slot] == key;", "        return valid[slot % N] && keys[slot % N] == key;"),
    "storage-store-no-bound": ("    void Store(std::size_t slot, const SyncKey& key) {\n        if (slot >= N) {\n            return;\n        }\n", "    void Store(std::size_t slot, const SyncKey& key) {\n        slot %= N;\n"),
    "storage-base-overlaps": ("inline constexpr std::size_t ComputeStorageSlotBase = NumGraphicsStorageStages * GraphicsStorageSlotsPerStage;", "inline constexpr std::size_t ComputeStorageSlotBase = NumGraphicsStorageStages * GraphicsStorageSlotsPerStage - 1;"),
    "sync-key-ignored": ("        return slot < N && valid[slot] && keys[slot] == key; // a slot out of range is never clean", "        return slot < N && valid[slot] && ((void)key, true);"),
    "sync-forget-keeps": ("        valid[slot] = false;\n    }\n    void Clear() {\n        valid.fill(false);", "        (void)slot;\n    }\n    void Clear() {\n        valid.fill(false);"),
    "sync-clear-keeps": ("        valid.fill(false);\n    }\n\nprivate:\n    std::array<SyncKey, N>", "        (void)valid;\n    }\n\nprivate:\n    std::array<SyncKey, N>"),
    "after-sync-ignores-move": ("have_before && have_after && before == after ? SyncStep::Store", "have_before && have_after && ((void)before, (void)after, true) ? SyncStep::Store"),
    "after-sync-ignores-before": ("have_before && have_after && before == after ? SyncStep::Store", "((void)have_before, have_after) && before == after ? SyncStep::Store"),
    "after-sync-ignores-after": ("have_before && have_after && before == after ? SyncStep::Store", "((void)have_after, have_before) && before == after ? SyncStep::Store"),
    # AUD-B1: the kept binding's wait with Accurate fences.
    "aud-b1-always-false": ("    return accurate_fences && has_buffer;", "    return ((void)accurate_fences, (void)has_buffer, false);"),
    "aud-b1-ignores-has-buffer": ("    return accurate_fences && has_buffer;", "    return ((void)has_buffer, accurate_fences);"),
    "aud-b1-ignores-accurate": ("    return accurate_fences && has_buffer;", "    return ((void)accurate_fences, has_buffer);"),
    "take-keeps": ("return {take(c.update_hits),", "return {c.update_hits.load(std::memory_order_relaxed),"),
    "line-sync-as-update": ("<< \"/s; syncs skipped \" << rate(t.sync_hits)", "<< \"/s; syncs skipped \" << rate(t.update_hits)"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/buffer_cache/geometry_binding_memo.h", TEST,
                                 "[geometry-memo]", MUTATIONS, OUT, "geometry-binding-memo mutants", sys.argv[1:]))
