# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Mutation check for docs/draw-path-plan.md 29 (PD-2 E3, render_thread=verify): the render thread's register view.

Mutates a COPY of src/video_core/render_view.h (the copy precedes src/ on the include path; the source is never
touched), builds src/tests/video_core/render_view.cpp against it and runs every [render-view] case alone through the
shared Catch2 executor via tools/common/header_mutants.py. Only a normal CHECK/REQUIRE failure kills a mutant.

Left out on purpose: merging two packets recorded in one tick into one span or keeping them apart (PacketTicks answers
the same either way: an equivalent mutant)."""
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools" / "common"))
import header_mutants  # noqa: E402

OUT = Path(os.environ.get("RENDER_VIEW_MUTANTS_OUT",
                          Path(os.environ.get("TMPDIR", "/tmp")) / "render-view-mutants"))
HEADER = ROOT / "src/video_core/render_view.h"
TEST = ROOT / "src/tests/video_core/render_view.cpp"

# Each pattern must occur exactly once in the header.
MUTATIONS = {
    # The written words and the delta.
    "written-count-every-note": ("count += (word & bit) == 0 ? 1 : 0;", "count += 1;"),
    "pack-no-flags": ("            if (const std::size_t flag = table[index]; flag != 0) {\n                out.raised.Set(flag);",
                      "            if (const std::size_t flag = table[index]; false && flag != 0) {\n                out.raised.Set(flag);"),
    "pack-null-entry-raises": ("flag = table[index]; flag != 0)", "flag = table[index]; true)"),
    "pack-overflow-off-by-one": ("out.overflow = written.Count() > MaxPairs;", "out.overflow = written.Count() >= MaxPairs;"),
    "pack-seed-ignored": ("out.seed = seed || out.overflow;", "out.seed = (seed && false) || out.overflow;"),
    "pack-not-cleared": ("    out.seed = seed || out.overflow;\n    written.Clear();", "    out.seed = seed || out.overflow;"),
    # PD2-E3-B1: a running HLE program's fields re-noted at each of its draws.
    "pack-at-draw-ignores-open-writer": ("    if (open_writer) {\n        note_open_writer(written);",
                                         "    if (false && open_writer) {\n        note_open_writer(written);"),
    # E4a: the handle capture.
    "capture-not-sealed": ("        sealed = true;\n    }\n    /// R: the captured word", "        sealed = false;\n    }\n    /// R: the captured word"),
    "capture-duplicate-last": ("std::stable_sort(words.begin(), words.end(),", "std::sort(words.rbegin(), words.rend(),"),
    "capture-read-memory": ("    if (use == CaptureUse::Read) {\n        result = CaptureResult::Hit;\n        return captured;",
                            "    if (use == CaptureUse::Read) {\n        result = CaptureResult::Hit;\n        return read_memory();"),
    "capture-compare-not-counted": ("result = memory == captured ? CaptureResult::Hit : CaptureResult::Differs;",
                                    "result = CaptureResult::Hit; (void)captured;"),
    "posting-line-no-read-ahead": ("\"; read ahead (declared leftover, process) \" + std::to_string(read_ahead)",
                                   "\"; read ahead (declared leftover, process) \" + std::to_string(0 * read_ahead)"),
    "posting-line-no-pool-unmapped": ("std::to_string(pool_unmapped) + \", pools dropped (process) \"",
                                      "std::to_string(0 * pool_unmapped) + \", pools dropped (process) \""),
    "classify-index-conversion-ignored": ("    if (f.index_conversion) {\n        return LendReason::IndexConversion;",
                                          "    if (false && f.index_conversion) {\n        return LendReason::IndexConversion;"),
    # PD2-E4-B2 (fourth round): Accurate fences lend before E's half.
    "classify-buffer-sync-ignored": ("    if (f.buffer_sync) {\n        return LendReason::BufferSync;",
                                     "    if (false && f.buffer_sync) {\n        return LendReason::BufferSync;"),
    # E4e: blocks and records of handle tables (docs/draw-path-plan.md 31).
    "classify-gpu-modified-ignored": ("    if (f.handle_table_gpu_modified) {\n        return LendReason::HandleTableGpuModified;",
                                      "    if (false && f.handle_table_gpu_modified) {\n        return LendReason::HandleTableGpuModified;"),
    "key-stage-collides": ("return static_cast<std::uint32_t>(stage << 16 | (index & 0xffff));",
                           "return static_cast<std::uint32_t>(stage + index);"),
    "block-found-unsealed": ("        if (!sealed) {\n            return nullptr;\n        }\n        for (std::size_t i = 0; i < blocks_used; ++i) {",
                             "        for (std::size_t i = 0; i < blocks_used; ++i) {"),
    "record-found-unsealed": ("        if (!sealed) {\n            return nullptr;\n        }\n        for (std::size_t i = 0; i < records_used; ++i) {",
                              "        for (std::size_t i = 0; i < records_used; ++i) {"),
    "block-stale-after-clear": ("for (std::size_t i = 0; i < blocks_used; ++i) {", "for (std::size_t i = 0; i < blocks.size(); ++i) {"),
    "record-stale-after-clear": ("for (std::size_t i = 0; i < records_used; ++i) {", "for (std::size_t i = 0; i < records.size(); ++i) {"),
    "block-bytes-kept": ("        block.bytes.clear();\n", ""),
    "block-base-kept": ("        block.base = 0;\n", ""),
    "block-past-bound-kept": ("        block.past_bound_bytes = 0;\n", ""),
    "block-storage-freed": ("        block.bytes.clear();\n", "        block.bytes.clear();\n        block.bytes.shrink_to_fit();\n"),
    "record-not-reset": ("        record = RecordCapture{};\n", ""),
    "compare-block-null-hit": ("    if (captured == nullptr) {\n        return CaptureResult::Miss;\n    }\n    const bool same",
                               "    if (captured == nullptr) {\n        return CaptureResult::Hit;\n    }\n    const bool same"),
    "compare-block-ignores-base": ("const bool same = captured->base == base &&", "const bool same = (void(base), true) &&"),
    "compare-block-ignores-past-bound": ("captured->past_bound_bytes == past_bound_bytes &&", "(void(past_bound_bytes), true) &&"),
    "compare-block-prefix": ("std::equal(bytes.begin(), bytes.end(), captured->bytes.begin(), captured->bytes.end())",
                             "std::equal(bytes.begin(), bytes.end(), captured->bytes.begin())"),
    "compare-record-null-hit": ("    if (captured == nullptr) {\n        return CaptureResult::Miss;\n    }\n    return captured->SameResult",
                                "    if (captured == nullptr) {\n        return CaptureResult::Hit;\n    }\n    return captured->SameResult"),
    "record-ignores-outcome": ("return outcome == other.outcome && tic", "return tic"),
    "record-ignores-tsc": ("tsc == other.tsc && unbound", "unbound"),
    "record-ignores-unbound-bank": ("unbound_bank == other.unbound_bank && unbound_source", "unbound_source"),
    "record-ignores-unbound-source": ("unbound_source == other.unbound_source &&", "true &&"),
    "record-ignores-has-index": ("has_index == other.has_index && index", "index"),
    "record-ignores-index": ("index == other.index && base", "base"),
    "record-ignores-size": ("base == other.base && size == other.size;", "base == other.base;"),
    # E5 step 4a: where E caught R up (docs/draw-path-plan.md 32).
    "sites-not-taken": ("s.catch_up_sites[i] = take(catch_up_sites[i]);",
                        "s.catch_up_sites[i] = catch_up_sites[i].load(std::memory_order_relaxed);"),
    "sites-line-omitted": ("        if (c.catch_up_sites[i] != 0) {", "        if (false && c.catch_up_sites[i] != 0) {"),
    "sites-line-wrong-name": ("CatchUpSiteName(static_cast<CatchUpSite>(i)) + \" \" +", "CatchUpSiteName(CatchUpSite::Other) + \" \" +"),
    "sites-line-no-none": ("    if (!any) {\n        line += \" none\";\n    }\n    line += \"; stream writes:",
                           "    line += \"; stream writes:"),
    # E5 step 4b: which counter reports are posted, and the posted packets on the line.
    "posts-query-any-counter": ("return samples_counter && !(is_fence && fences_delayed);", "return (void(samples_counter), !(is_fence && fences_delayed));"),
    "posts-query-delayed-fence": ("return samples_counter && !(is_fence && fences_delayed);", "return (void(is_fence), void(fences_delayed), samples_counter);"),
    "posts-query-no-fence": ("return samples_counter && !(is_fence && fences_delayed);", "return (void(fences_delayed), samples_counter && !is_fence);"),
    "posted-clears-not-taken": ("s.posted_clears = take(posted_clears);", "s.posted_clears = posted_clears.load(std::memory_order_relaxed);"),
    "posted-queries-as-clears": ("\", counter reports posted \" + per_second(c.posted_queries)", "\", counter reports posted \" + per_second(c.posted_clears)"),
    # PD2-E4e-B1: the proof and the copy through one stable translation.
    "clean-unstable-accepted": ("    if (!MapGeneration::Stable(before)) {\n        return LendReason::HandleTables;",
                                "    if (false && !MapGeneration::Stable(before)) {\n        return LendReason::HandleTables;"),
    "clean-after-ignored": ("    if (read_generation() != before) {", "    if (false && read_generation() != before) {"),
    "clean-modified-read": ("if (const LendReason checked = check_clean(); checked != LendReason::Posted) {",
                            "if (const LendReason checked = check_clean(); checked == LendReason::HandleTables) {"),
    "clean-read-reason-lost": ("    return captured;\n}", "    (void)captured;\n    return LendReason::Posted;\n}"),
    # PD2-E5-B2: the samples room posted clears, reports and resets may use.
    "budget-valid-ignored-step": ('        if (!valid || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin) {', "        if (room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin) {"),
    "budget-valid-ignored-query": ('        if (!valid || room.packets <= Margin || room.reports <= Margin) {', "        if (room.packets <= Margin || room.reports <= Margin) {"),
    "budget-step-ignores-packets": ('        if (!valid || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin) {', "        if (!valid || room.slices <= Margin || room.bank_slots <= Margin) {"),
    "budget-step-ignores-slices": ('        if (!valid || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin) {', "        if (!valid || room.packets <= Margin || room.bank_slots <= Margin) {"),
    "budget-step-ignores-banks": ('        if (!valid || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin) {', "        if (!valid || room.packets <= Margin || room.slices <= Margin) {"),
    "budget-step-packets-not-strict": ('        if (!valid || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin) {', "        if (!valid || room.packets < Margin || room.slices <= Margin || room.bank_slots <= Margin) {"),
    "budget-step-slices-not-strict": ('        if (!valid || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin) {', "        if (!valid || room.packets <= Margin || room.slices < Margin || room.bank_slots <= Margin) {"),
    "budget-step-banks-not-strict": ('        if (!valid || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin) {', "        if (!valid || room.packets <= Margin || room.slices <= Margin || room.bank_slots < Margin) {"),
    "budget-step-keeps-slot": ("        --room.slices;\n        --room.bank_slots;\n        return true;", "        --room.slices;\n        return true;"),
    "budget-step-keeps-slice": ("        --room.slices;\n        --room.bank_slots;\n        return true;", "        --room.bank_slots;\n        return true;"),
    "budget-draw-refuses-nothing": ("    [[nodiscard]] bool TryReserveDraw() {\n        return TryReserveStep();", "    [[nodiscard]] bool TryReserveDraw() {\n        return valid;"),
    "budget-query-ignores-reports": ('        if (!valid || room.packets <= Margin || room.reports <= Margin) {', "        if (!valid || room.packets <= Margin) {"),
    "budget-query-ignores-packets": ('        if (!valid || room.packets <= Margin || room.reports <= Margin) {', "        if (!valid || room.reports <= Margin) {"),
    "budget-query-keeps-packet": ("MayCross(address, width)) {\n            --room.packets;\n        }", "MayCross(address, width)) {\n        }"),
    "budget-reset-ignores-packets": ('        if (!valid || room.packets <= Margin || room.slices <= Margin) {', "        if (!valid || room.slices <= Margin) {"),
    "budget-reset-ignores-slices": ('        if (!valid || room.packets <= Margin || room.slices <= Margin) {', "        if (!valid || room.packets <= Margin) {"),
    "budget-reset-not-strict": ('        if (!valid || room.packets <= Margin || room.slices <= Margin) {', "        if (!valid || room.packets <= Margin || room.slices < Margin) {"),
    "budget-reset-not-taken": ("        --room.slices;\n        return true;\n    }\n    [[nodiscard]] const SamplesPressure& Room()", "        return true;\n    }\n    [[nodiscard]] const SamplesPressure& Room()"),
    # PD2-E5-A1: the conditional-rendering classification, the window's counters and their segment.
    "acr-override-ignored": ("    if (override_mode != AcrUseRenderEnable) {\n        return AcrKind::Override;\n    }\n", "    (void)override_mode;\n"),
    "acr-override-inverted": ("if (override_mode != AcrUseRenderEnable) {", "if (override_mode == AcrUseRenderEnable) {"),
    "acr-true-as-false": ("    case AcrModeTrue:\n        return AcrKind::True;", "    case AcrModeTrue:\n        return AcrKind::False;"),
    "acr-false-as-true": ("    case AcrModeFalse:\n        return AcrKind::False;", "    case AcrModeFalse:\n        return AcrKind::True;"),
    "acr-conditional-as-compare": ("    case AcrModeConditional:\n        return AcrKind::Conditional;", "    case AcrModeConditional:\n        return AcrKind::CompareValues;"),
    "acr-ifnotequal-dropped": ("    case AcrModeIfEqual:\n    case AcrModeIfNotEqual:\n        return AcrKind::CompareValues;", "    case AcrModeIfEqual:\n        return AcrKind::CompareValues;"),
    "acr-unknown-as-conditional": ("    default:\n        return AcrKind::Unknown;\n    }\n}", "    default:\n        return AcrKind::Conditional;\n    }\n}"),
    "acr-override-not-taken": ("        s.acr_override = take(acr_override);", "        s.acr_override = acr_override.load(std::memory_order_relaxed);"),
    "acr-fast-posted-not-taken": ("        s.acr_fast_posted = take(acr_fast_posted);", "        s.acr_fast_posted = acr_fast_posted.load(std::memory_order_relaxed);"),
    "acr-fast-skipped-lost": ("        s.acr_fast_skipped = take(acr_fast_skipped);", "        (void)take(acr_fast_skipped);"),
    "acr-compare-taken-from-conditional": ("        s.acr_compare_values = take(acr_compare_values);", "        s.acr_compare_values = take(acr_conditional);"),
    "acr-segment-always-empty": ("    if (total == 0 && !always) {\n        return {};\n    }", "    (void)always;\n    if (total == 0) {\n        return {};\n    }"),
    "acr-segment-never-empty": ("    if (total == 0 && !always) {\n        return {};\n    }", "    (void)total;\n    (void)always;\n    if (false) {\n        return {};\n    }"),
    "acr-total-skips-compare": ("c.acr_conditional + c.acr_compare_values;\n    if (total", "c.acr_conditional;\n    if (total"),
    "acr-line-true-as-false": ("\", true \" + per_second(c.acr_true) +", "\", true \" + per_second(c.acr_false) +"),
    # PD2-E5-A2: the fast path's decision.
    "acr-fast-ignores-active": ("        return hcr_may_be_active ? AcrPath::FastPostEnd : AcrPath::FastSkipNoOp;", "        (void)hcr_may_be_active;\n        return AcrPath::FastSkipNoOp;"),
    "acr-fast-always-posts": ("        return hcr_may_be_active ? AcrPath::FastPostEnd : AcrPath::FastSkipNoOp;", "        (void)hcr_may_be_active;\n        return AcrPath::FastPostEnd;"),
    "acr-fast-inverted": ("        return hcr_may_be_active ? AcrPath::FastPostEnd : AcrPath::FastSkipNoOp;", "        return hcr_may_be_active ? AcrPath::FastSkipNoOp : AcrPath::FastPostEnd;"),
    "acr-override-slow": ("    case AcrKind::Override:\n    case AcrKind::True:\n    case AcrKind::False:\n        return hcr", "    case AcrKind::Override:\n        break;\n    case AcrKind::True:\n    case AcrKind::False:\n        return hcr"),
    "acr-true-slow": ("    case AcrKind::Override:\n    case AcrKind::True:\n    case AcrKind::False:\n        return hcr", "    case AcrKind::True:\n        break;\n    case AcrKind::Override:\n    case AcrKind::False:\n        return hcr"),
    "acr-false-slow": ("    case AcrKind::Override:\n    case AcrKind::True:\n    case AcrKind::False:\n        return hcr", "    case AcrKind::False:\n        break;\n    case AcrKind::Override:\n    case AcrKind::True:\n        return hcr"),
    "acr-unknown-fast": ("    case AcrKind::Conditional:\n    case AcrKind::CompareValues:\n    case AcrKind::Unknown:\n        break;\n    }\n    return AcrPath::SlowCatchUp;",
                         "    case AcrKind::Conditional:\n    case AcrKind::CompareValues:\n        break;\n    case AcrKind::Unknown:\n        return AcrPath::FastSkipNoOp;\n    }\n    return AcrPath::SlowCatchUp;"),
    "acr-compare-fast": ("    case AcrKind::Conditional:\n    case AcrKind::CompareValues:\n    case AcrKind::Unknown:\n        break;\n    }\n    return AcrPath::SlowCatchUp;",
                         "    case AcrKind::Conditional:\n    case AcrKind::Unknown:\n        break;\n    case AcrKind::CompareValues:\n        return AcrPath::FastSkipNoOp;\n    }\n    return AcrPath::SlowCatchUp;"),
    "acr-after-slow-ignores-answer": ("    return answered_active || ClassifyAcrKind(override_mode, render_mode) == AcrKind::Unknown;", "    (void)answered_active;\n    return ClassifyAcrKind(override_mode, render_mode) == AcrKind::Unknown;"),
    "acr-after-slow-ignores-unknown": ("    return answered_active || ClassifyAcrKind(override_mode, render_mode) == AcrKind::Unknown;", "    (void)override_mode; (void)render_mode;\n    return answered_active;"),
    "acr-after-slow-unknown-or-override": ("ClassifyAcrKind(override_mode, render_mode) == AcrKind::Unknown;\n}", "ClassifyAcrKind(override_mode, render_mode) != AcrKind::Conditional;\n}"),
    "packet-end-merged": ("enum class PacketKind : std::uint8_t { Draw, Clear, Query, ResetCounter, EndConditionalRendering };", "enum class PacketKind : std::uint8_t { Draw, Clear, Query, ResetCounter, EndConditionalRendering = ResetCounter };"),
    "budget-invalidate-noop": ("    void Invalidate() {\n        valid = false;", "    void Invalidate() {\n        (void)valid;"),
    "line-resets-as-reports": ("\", counter resets posted \" + per_second(c.posted_resets)", "\", counter resets posted \" + per_second(c.posted_queries)"),
    "drains-posted-taken": ("s.samples_drains_posted = samples_drains_posted.load(std::memory_order_relaxed);",
                            "s.samples_drains_posted = take(samples_drains_posted);"),
    # The view.
    "apply-flags-not-masked": ("flags = flags | (delta.raised & owners.Forwarded());", "flags = flags | (delta.raised & (owners.Forwarded() | delta.raised));"),
    "apply-words-skipped": ("            words[delta.pairs[i].index] = delta.pairs[i].value;", "            (void)i;"),
    "seed-flags-unmasked": ("        flags = engine_flags & owners.Forwarded();\n        seeded = true;",
                            "        flags = engine_flags & (owners.Forwarded() | engine_flags);\n        seeded = true;"),
    "compare-flags-includes-shared": ("return (flags ^ engine_flags) & owners.r_only;",
                                      "return (flags ^ engine_flags) & owners.Forwarded();"),
    "compare-words-first-last": ("                if (diff.count++ == 0) {", "                if (++diff.count != 0) {"),
    "take-flags-ignored": ("    void TakeFlags(const FlagMask& engine_flags, const FlagOwnership& owners) {\n        flags = engine_flags & owners.Forwarded();",
                           "    void TakeFlags(const FlagMask& engine_flags, const FlagOwnership& owners) {\n        (void)engine_flags; (void)owners;"),
    # E4's flag move.
    "move-clears-shared": ("engine_flags = engine_flags.Without(owners.r_only);", "engine_flags = engine_flags.Without(owners.Forwarded());"),
    "move-keeps-r-on-e": ("engine_flags = engine_flags.Without(owners.r_only);",
                          "engine_flags = engine_flags.Without(owners.r_only & FlagMask{});"),
    # The lend reasons.
    "classify-texture-before-diagnostic": ("    if (f.diagnostic) {\n        return LendReason::Diagnostic;\n    }\n    if (f.kind == DrawKind::Texture) {\n        return LendReason::DrawTexture;\n    }",
                                           "    if (f.kind == DrawKind::Texture) {\n        return LendReason::DrawTexture;\n    }\n    if (f.diagnostic) {\n        return LendReason::Diagnostic;\n    }"),
    "classify-mesh-ignored": ("    if (f.mesh) {\n        return LendReason::Mesh;", "    if (false && f.mesh) {\n        return LendReason::Mesh;"),
    "classify-verify-after-kind": ("    if (f.verify_due) {\n        return LendReason::Verify;\n    }\n    return ClassifyKind(f);",
                                   "    if (const LendReason kind = ClassifyKind(f); kind != LendReason::Posted) {\n        return kind;\n    }\n    return f.verify_due ? LendReason::Verify : LendReason::Posted;"),
    # The packet ticks.
    "ticks-order-unchecked": ("if (packet <= last_packet || tick < last_tick) {", "if (false) {"),
    "ticks-free-unrecorded": ("return packet <= CompletedPacket(completed_tick);", "(void)CompletedPacket(completed_tick); return packet != 0;"),
    "ticks-completed-strict": ("while (!spans.empty() && spans.front().tick <= completed_tick) {",
                               "while (!spans.empty() && spans.front().tick < completed_tick) {"),
    # The played position.
    "played-ignores-marks": ("return marks.empty() ? e_consumed :", "return true ? e_consumed :"),
    "played-drops-unplayed": ("while (!marks.empty() && marks.front().packet <= r_played) {",
                              "while (!marks.empty() && marks.front().packet <= r_played + 1) {"),
    "played-ignores-e": ("(marks.front().position < e_consumed ? marks.front().position : e_consumed)", "marks.front().position"),
    # The counters and the line.
    "take-resets-totals": ("s.word_diffs = word_diffs.load(std::memory_order_relaxed);", "s.word_diffs = take(word_diffs);"),
    "take-keeps-compared": ("s.compared = take(compared);", "s.compared = compared.load(std::memory_order_relaxed);"),
    "line-resyncs-as-seeds": ("\", flags taken after an entry \" + per_second(c.resyncs)", "\", flags taken after an entry \" + per_second(c.seeds)"),
    # PD2-E5-H1: HandleCapture arena and CompareBlock.
    "h1-arena-growth-drops-prior": ("            if (arena_used > 0) {\n                std::memcpy(next.get(), arena.get(), arena_used);\n            }",
                                    "            if (false && arena_used > 0) {\n                std::memcpy(next.get(), arena.get(), arena_used);\n            }"),
    "h1-clear-keeps-arena-used": ("        arena_used = 0;\n", ""),
    "h1-block-bytes-drops-offset": ("        if (block.size == 0) {\n            return {};\n        }\n        return {arena.get() + block.offset, block.size};",
                                    "        if (block.size == 0) {\n            return {};\n        }\n        return {arena.get(), block.size};"),
    "h1-compare-block-ignores-bytes": ("    const bool same = captured->base == base && captured->past_bound_bytes == past_bound_bytes &&\n                      std::equal(bytes.begin(), bytes.end(), captured_bytes.begin(), captured_bytes.end());",
                                       "    (void)captured_bytes;\n    (void)bytes;\n    const bool same = captured->base == base && captured->past_bound_bytes == past_bound_bytes;"),
    "h1-compare-block-ignores-base": ("    const bool same = captured->base == base && captured->past_bound_bytes == past_bound_bytes &&",
                                      "    (void)base;\n    const bool same = captured->past_bound_bytes == past_bound_bytes &&"),
    # PD2-E5-D1: OCCL_LEAN candidate and the sleep by site.
    "d1o-ignores-eligible": ("if (!fragment_eligible || alpha_to_coverage || alpha_test) {", "(void)fragment_eligible; if (alpha_to_coverage || alpha_test) {"),
    "d1o-ignores-a2c": ("if (!fragment_eligible || alpha_to_coverage || alpha_test) {", "(void)alpha_to_coverage; if (!fragment_eligible || alpha_test) {"),
    "d1o-ignores-alpha-test": ("if (!fragment_eligible || alpha_to_coverage || alpha_test) {", "(void)alpha_test; if (!fragment_eligible || alpha_to_coverage) {"),
    "d1o-ignores-inactive": ("        if (!rt_active[i]) {\n            continue;\n        }", "        (void)rt_active;\n"),
    "d1o-common-ignored": ("(color_mask_common ? color_masks[0] : color_masks[i]) != 0", "(void)color_mask_common, color_masks[i] != 0"),
    "d1o-count-ignored": ("const std::uint32_t count = rt_count < 8 ? rt_count : 8;", "const std::uint32_t count = 8; (void)rt_count;"),
    "d1o-sleep-site-wrong": ("ms_per_second(c.catch_up_sleep_ticks[i]);", "ms_per_second(c.catch_up_sleep_ticks[0]);"),
    "d1o-slot-dropped": ("        if (c.slot_wait_sleep_ticks != 0) {", "        if (false) {"),
    "d1o-sleep-take-dropped": ("s.slot_wait_sleep_ticks = take(slot_wait_sleep_ticks);", "s.slot_wait_sleep_ticks = slot_wait_sleep_ticks.load(std::memory_order_relaxed);"),
    # L4-1: the samples budget's superset and its refresh with R caught up.
    "l41-cross-ignored": ("            if (overlaps && !same) {\n                return true;", "            if (false && overlaps && !same) {\n                return true;"),
    "l41-identical-crosses": ("            if (overlaps && !same) {", "            if (((void)same, overlaps)) {"),
    "l41-unknown-as-known": ("        if (!room.regions_known || room.regions_overflow || MayCross(address, width)) {", "        if (room.regions_overflow || MayCross(address, width)) {"),
    "l41-overflow-ignored": ("        if (!room.regions_known || room.regions_overflow || MayCross(address, width)) {", "        if (!room.regions_known || MayCross(address, width)) {"),
    "l41-always-a-packet": ("        if (!room.regions_known || room.regions_overflow || MayCross(address, width)) {", "        if (true) {"),
    "l41-posted-not-added": ("            room.regions[room.region_count++] = {address, width};", "            (void)address;"),
    "l41-overflow-not-marked": ("        } else {\n            room.regions_overflow = true;\n        }\n        return true;", "        }\n        return true;"),
    "l41-refresh-removed": ("        if (valid && caught_up) {\n            Refresh(pressure(with_regions));\n        }", "        (void)caught_up;\n        (void)pressure;\n        (void)with_regions;"),
    "l41-caught-up-false": ("        if (valid && caught_up) {", "        if (valid && ((void)caught_up, false)) {"),
    "l41-refresh-when-invalid": ("        if (valid && caught_up) {", "        if (caught_up) {"),
    "l41-query-without-regions": ("        RefreshIfCaughtUp(caught_up, pressure, true);\n        return TryReserveQuery(address, width);", "        RefreshIfCaughtUp(caught_up, pressure, false);\n        return TryReserveQuery(address, width);"),
    "l41-seal-cross-is-defect": ("    return cause != SealCause::Cross;", "    return ((void)cause, true);"),
    "l41-seal-other-not-defect": ("    return cause != SealCause::Cross;", "    return cause != SealCause::Cross && cause != SealCause::Other;"),
    "l41-seal-take-keeps": ("            s.samples_seals_posted[i] = take(samples_seals_posted[i]);", "            s.samples_seals_posted[i] = samples_seals_posted[i].load(std::memory_order_relaxed);"),
    "l41-seal-line-reset-as-slices": ("std::to_string(at(SealCause::Reset))", "std::to_string(at(SealCause::Slices))"),
    # L4-0: E's timed waits and their line.
    "l40-no-end-stamp": ("            const std::uint64_t end = clock();\n            counter->fetch_add(end > start ? end - start : 0, std::memory_order_relaxed);",
                         "            counter->fetch_add(0, std::memory_order_relaxed);"),
    "l40-start-not-taken": ("        if (counter != nullptr) {\n            start = clock();\n        }", ""),
    "l40-stamps-without-counter": ("        if (counter != nullptr) {\n            start = clock();", "        if (true) {\n            start = clock();"),
    "l40-take-keeps-other": ("            s.other_wait_ticks[i] = take(other_wait_ticks[i]);", "            s.other_wait_ticks[i] = other_wait_ticks[i].load(std::memory_order_relaxed);"),
    "l40-total-without-other": ("    for (const std::uint64_t ticks : c.other_wait_ticks) {\n        total += ticks;\n    }", ""),
    "l40-other-unprinted": ("line += std::string{any ? \", \" : \" \"} + OtherWaitNames[i] + \" \" + ms_per_second(c.other_wait_ticks[i]);",
                            "(void)i;"),
    # PD2-E5-B5: the posted fragment barrier's counter and line.
    "b5-take-keeps": ("s.posted_fragment_barriers = take(posted_fragment_barriers);", "s.posted_fragment_barriers = posted_fragment_barriers.load(std::memory_order_relaxed);"),
    "b5-take-dropped": ("s.posted_fragment_barriers = take(posted_fragment_barriers);", ""),
    "b5-line-as-resets": ("per_second(c.posted_fragment_barriers) + \", run on E", "per_second(c.posted_resets) + \", run on E"),
    "b5-kind-aliased": ("EndConditionalRendering, FragmentBarrier };", "EndConditionalRendering, FragmentBarrier = EndConditionalRendering };"),
    # PD2-E5-M1: macro_query_reads=stale.
    "mq-ignores-policy": ("const bool stale = in.render_thread_on && in.stale_policy && in.in_macro_read", "const bool stale = in.render_thread_on && in.in_macro_read"),
    "mq-ignores-render-thread": ("const bool stale = in.render_thread_on && in.stale_policy", "const bool stale = in.stale_policy"),
    "mq-ignores-scope": ("in.stale_policy && in.in_macro_read && in.on_lender", "in.stale_policy && in.on_lender"),
    "mq-ignores-lender": ("in.in_macro_read && in.on_lender && in.lists_fed", "in.in_macro_read && in.lists_fed"),
    "mq-ignores-lists": ("in.on_lender && in.lists_fed &&", "in.on_lender &&"),
    "mq-ignores-uncertain": ("in.lists_fed &&\n                       !in.rt_marking_uncertain && in.any_query", "in.lists_fed &&\n                       in.any_query"),
    "mq-needs-no-query": ("!in.rt_marking_uncertain && in.any_query &&", "!in.rt_marking_uncertain &&"),
    "mq-ignores-image": ("in.any_query && !in.any_image &&", "in.any_query &&"),
    "mq-ignores-pool": ("!in.any_image && !in.any_pool &&", "!in.any_image &&"),
    "mq-ignores-render-target": ("!in.any_pool &&\n                       !in.any_render_target &&", "!in.any_pool &&"),
    "mq-ignores-gpu-written": ("!in.any_render_target && !in.any_buffer_gpu_written;", "!in.any_render_target;"),
    "mq-scope-not-restored": ("        armed = saved;", "        armed = false;"),
    "mq-scope-never-armed": ("    MacroQueryReadScope() noexcept : saved{armed} {\n        armed = true;", "    MacroQueryReadScope() noexcept : saved{armed} {"),
    "mq-scope-global": ("static inline thread_local bool armed{false};", "static inline bool armed{false};"),
    "mq-take-keeps-stale": ("s.macro_query_reads_stale = take(macro_query_reads_stale);", "s.macro_query_reads_stale = macro_query_reads_stale.load(std::memory_order_relaxed);"),
    "mq-line-segments-as-calls": ("per_second(c.rt_mark_calls) + \" (segments translated \" +\n           per_second(c.rt_mark_segments)", "per_second(c.rt_mark_calls) + \" (segments translated \" +\n           per_second(c.rt_mark_calls)"),
    "mq-line-inactive-says-nothing": ("    if (!render_thread_on) {\n        return \"; macro_query_reads=stale: inactive (render_thread is not on)\";\n    }", "    (void)render_thread_on;\n"),
}


if __name__ == "__main__":
    sys.exit(header_mutants.main(ROOT, HEADER, "video_core/render_view.h", TEST, "[render-view]", MUTATIONS,
                                 OUT, "render-view mutants", sys.argv[1:]))
