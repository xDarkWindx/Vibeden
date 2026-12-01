# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 29.4 (PD-2 E4d): video_core/render_pages.h, the stream-write guard's page marks
and the read-ahead leftover. Mutates a COPY of the header and runs the [render-view] cases of
src/tests/video_core/render_view.cpp alone through tools/common/header_mutants.py; only an assertion kills."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("RENDER_PAGES_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "render-pages-mutants"))
HEADER = ROOT / "src/video_core/render_pages.h"
TEST = ROOT / "src/tests/video_core/render_view.cpp"

MUTATIONS = {
    # docs/critical-path-study.md 10.153 U4: the retire epoch out of the render target memo's key (the fast path and the
    # per-range cache), a kept pool without its last use, and a kept pool that drops its ranges without handing them over.
    "memo-epoch-out-of-key": ("        return valid && memory_id == memory_id_ && generation == generation_ && epoch == epoch_;",
                              "        return (void)epoch_, valid && memory_id == memory_id_ && generation == generation_;"),
    "range-cache-epoch-out-of-key": ("        if (generation == current_generation && epoch == current_epoch) {",
                                     "        if (generation == current_generation) {"),
    # docs/critical-path-study.md 10.147 DC3-B4: the image a posted dispatch's texture half registers on R, counted apart.
    "dc3-dispatch-images-not-counted": ("    if (playing_dispatch) {\n        counters.dispatch_images.fetch_add(1, std::memory_order_relaxed);",
                                        "    if (false) {\n        counters.dispatch_images.fetch_add(1, std::memory_order_relaxed);"),
    "dc3-dispatch-images-every-packet": ("    if (playing_dispatch) {\n        counters.dispatch_images.fetch_add(1, std::memory_order_relaxed);",
                                         "    if (playing_dispatch || playing_packet != 0) {\n        counters.dispatch_images.fetch_add(1, std::memory_order_relaxed);"),
    "pool-no-last-use": ("                kept[i].last_use = packet; // U4: the one write per post", "                (void)packet;"),
    "pool-evict-no-release": ("            release(std::span<const DeviceRange>{kept[0].ranges}, kept[0].last_use);\n", ""),
    "pool-refresh-no-release": ("            release(std::span<const DeviceRange>{kept[i].ranges}, kept[i].last_use);\n", "            (void)release;\n"),
    "pool-pending-inclusive": ("            if (entry.last_use <= played || entry.last_use <= newest) {",
                               "            if (entry.last_use < played || entry.last_use <= newest) {"),
    "pool-ranges-kept-on-refresh": ("            kept[i].ranges.clear();\n            mark(kept[i].params, kept[i].ranges);",
                                    "            mark(kept[i].params, kept[i].ranges);"),
    "range-first-page-only": ("for (std::uint64_t page = first; page <= last && page < pages; ++page) {",
                              "for (std::uint64_t page = first; page <= last && page == first && page < pages; ++page) {"),
    "stamp-lowered": ("            (void)RaiseSerial(stamps[page], packet);",
                      "            stamps[page].store(SerialValue(packet), std::memory_order_relaxed);"),
    "stamp-u32-plain": ("            (void)RaiseSerial(stamps[page], packet);",
                        "            if (stamps[page].load() < SerialValue(packet)) {\n                stamps[page].store(SerialValue(packet));\n            }"),
    "written-after-inclusive": ("            return distance != 0 && distance <= kSerialWindow;",
                                "            return distance <= kSerialWindow;"),
    "written-after-u32-plain": ("            return distance != 0 && distance <= kSerialWindow;",
                                "            return (void)distance, stamps[page].load() > static_cast<std::uint32_t>(packet);"),
    "read-ahead-outside-packet": ("if (playing_packet == 0 || !marks->WrittenAfter(address, size, playing_packet)) {",
                                  "if (!marks->WrittenAfter(address, size, playing_packet)) {"),
    "read-ahead-not-counted": ("    counters.read_ahead.fetch_add(1, std::memory_order_relaxed);\n", ""),
    "pool-not-marked": ("            pool_words[page / 64].fetch_or(std::uint64_t{1} << (page % 64), std::memory_order_relaxed);",
                        "            (void)page;"),
    "pool-as-image": ("            return ((pool_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;",
                      "            return ((image_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;"),
    "pools-ignore-generation": ("        if (generation == marked_generation) {", "        if (true || generation == marked_generation) {"),
    "pools-same-twice": ("            if (kept[i].params == params) {\n                kept[i].last_use", "            if (false && kept[i].params == params) {\n                kept[i].last_use"),
    "guard-stable-ignores-move": ("    return before == after && MapGeneration::Stable(before);",
                                  "    return static_cast<void>(after), MapGeneration::Stable(before);"),
    "g1-skip-ignores-pending": ("    return !all_quiet || has_pending_removals;", "    return !all_quiet || (has_pending_removals && !has_pending_removals);"),
    "g1-skip-ignores-quiet": ("    return !all_quiet || has_pending_removals;", "    return has_pending_removals || (all_quiet && !all_quiet);"),
    "guard-stable-accepts-in-progress": ("    return before == after && MapGeneration::Stable(before);", "    return before == after;"),
    # PD2-RT-MEMO: the marked range cache.
    "rt-memo-prepare-no-reset": ("        entries = {};\n        current_generation = generation;\n        current_epoch = epoch;\n        return true;", "        current_generation = generation;\n        current_epoch = epoch;\n        return true;"),
    "rt-memo-prepare-always-resets": ("        if (generation == current_generation && epoch == current_epoch) {\n            return false;\n        }\n        entries = {};", "        if (false && generation == current_generation) {\n            return false;\n        }\n        entries = {};"),
    "rt-memo-prepare-silent": ("        current_epoch = epoch;\n        return true;", "        current_epoch = epoch;\n        return false;"),
    "rt-memo-lookup-ignores-memory": ("return entry.memory_id == memory_id && entry.gpu_addr == gpu_addr && entry.size == size\n                   ? LookupOutcome::Hit", "return (void(memory_id), entry.gpu_addr == gpu_addr && entry.size == size) ? LookupOutcome::Hit"),
    "rt-memo-lookup-ignores-addr": ("return entry.memory_id == memory_id && entry.gpu_addr == gpu_addr && entry.size == size\n                   ? LookupOutcome::Hit", "return entry.memory_id == memory_id && entry.size == size\n                   ? LookupOutcome::Hit"),
    "rt-memo-lookup-ignores-size": ("return entry.memory_id == memory_id && entry.gpu_addr == gpu_addr && entry.size == size\n                   ? LookupOutcome::Hit", "return entry.memory_id == memory_id && entry.gpu_addr == gpu_addr\n                   ? LookupOutcome::Hit"),
    "rt-memo-memory-id-truncated": (
        "return entry.memory_id == memory_id && entry.gpu_addr == gpu_addr",
        "return static_cast<std::uint32_t>(entry.memory_id) == static_cast<std::uint32_t>(memory_id) && entry.gpu_addr == gpu_addr"),
    "rt-memo-cold-as-collision": ("        if (entry.size == 0) {\n            return LookupOutcome::MissCold;", "        if (false) {\n            return LookupOutcome::MissCold;"),
    "rt-memo-empty-inserted": ("        if (size == 0) {\n            return;\n        }\n        entries[SlotOf", "        entries[SlotOf"),
    "rt-memo-unstable-inserted": ("        if (!certain || !GuardStable(before, after)) {", "        if (!certain || ((void)before, (void)after, false)) {"),
    "rt-memo-uncertain-inserted": ("        if (!certain || !GuardStable(before, after)) {", "        if (((void)certain, false) || !GuardStable(before, after)) {"),
    "rt-memo-insert-first-only": ("        for (std::size_t i = 0; i < count; ++i) {\n            Insert(memory_id, ranges[i].gpu_addr, ranges[i].size);", "        for (std::size_t i = 0; i < count && i < 1; ++i) {\n            Insert(memory_id, ranges[i].gpu_addr, ranges[i].size);"),
    "registration-not-marked": ("    marks->MarkImage(address, size);\n", ""),
    # PD2-E5-B1: a posted counter report's pages.
    "query-not-marked": ("            query_words[page / 64].fetch_or(std::uint64_t{1} << (page % 64), std::memory_order_relaxed);",
                         "            (void)page;"),
    "query-as-pool": ("            return ((query_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;",
                      "            return ((pool_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;"),
    "posted-use-ignores-query": ("return AnyImage(address, size) || AnyPool(address, size) || AnyQuery(address, size);",
                                 "return AnyImage(address, size) || AnyPool(address, size);"),
    "posted-use-ignores-pool": ("return AnyImage(address, size) || AnyPool(address, size) || AnyQuery(address, size);",
                                "return AnyImage(address, size) || AnyQuery(address, size);"),
    # PD2-E5-M1: the render target pages.
    "rt-not-marked": ("            render_target_words[page / 64].fetch_or(std::uint64_t{1} << (page % 64), std::memory_order_relaxed);",
                      "            (void)page;"),
    "rt-as-query": ("            return ((render_target_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;",
                    "            return ((query_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;"),
    "rt-marked-as-pool": ("            render_target_words[page / 64].fetch_or(std::uint64_t{1} << (page % 64), std::memory_order_relaxed);",
                          "            pool_words[page / 64].fetch_or(std::uint64_t{1} << (page % 64), std::memory_order_relaxed);"),
    "posted-use-includes-rt": ("return AnyImage(address, size) || AnyPool(address, size) || AnyQuery(address, size);",
                               "return AnyImage(address, size) || AnyPool(address, size) || AnyQuery(address, size) || AnyRenderTarget(address, size);"),
    "posted-use-ignores-image": ("return AnyImage(address, size) || AnyPool(address, size) || AnyQuery(address, size);",
                                 "return AnyPool(address, size) || AnyQuery(address, size);"),
}

# PD2-E4-B5: the producer's stable predicate, killed by the same cases through the guard.
MAP_HEADER = ROOT / "src/video_core/map_generation.h"
MAP_MUTATIONS = {
    "map-stable-even": ("        return (value & 1) == (kInitial & 1);", "        return (value & 1) == 0;"),
    "map-stable-always": ("        return (value & 1) == (kInitial & 1);", "        return static_cast<void>(value), true;"),
}

if __name__ == "__main__":
    names = sys.argv[1:]
    map_names = [name for name in names if name in MAP_MUTATIONS]
    header_names = [name for name in names if name not in MAP_MUTATIONS]
    status = 0
    if not names or header_names:
        status = header_mutants.main(ROOT, HEADER, "video_core/render_pages.h", TEST, "[render-view]", MUTATIONS,
                                     OUT, "render-pages mutants", header_names)
    if status == 0 and (not names or map_names):
        status = header_mutants.main(ROOT, MAP_HEADER, "video_core/map_generation.h", TEST, "[render-view]",
                                     MAP_MUTATIONS, OUT.parent / (OUT.name + "-map"), "map-generation mutants",
                                     map_names)
    sys.exit(status)
