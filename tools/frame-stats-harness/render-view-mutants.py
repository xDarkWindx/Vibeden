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
    "budget-draw-refuses-nothing": ("    [[nodiscard]] bool TryReserveDraw() {\n        return TryReserveStep();", "    [[nodiscard]] bool TryReserveDraw() {\n        return valid;"),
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
    "packet-end-merged": ('enum class PacketKind : std::uint8_t { Draw, Clear, Query, ResetCounter, EndConditionalRendering, FragmentBarrier, CarriedOnly, WaitForIdle, Blit };', 'enum class PacketKind : std::uint8_t { Draw, Clear, Query, ResetCounter, EndConditionalRendering = ResetCounter, FragmentBarrier, CarriedOnly, WaitForIdle, Blit };'),
    # docs/critical-path-study.md 10.129 B1 (posted_blit): the Blit packet, the decision to post and verify's disagreement.
    "b1-packet-blit-merged": ('CarriedOnly, WaitForIdle, Blit };', 'CarriedOnly, WaitForIdle, Blit = Clear };'),
    "b1-off-posts": ('    if (in.mode == PostedBlitMode::Off || !in.must_accelerate || !in.can_post) {',
                     '    if (((void)PostedBlitMode::Off, false) || !in.must_accelerate || !in.can_post) {'),
    "b1-must-accelerate-ignored": ('    if (in.mode == PostedBlitMode::Off || !in.must_accelerate || !in.can_post) {',
                                   '    if (in.mode == PostedBlitMode::Off || ((void)in.must_accelerate, false) || !in.can_post) {'),
    "b1-can-post-ignored": ('    if (in.mode == PostedBlitMode::Off || !in.must_accelerate || !in.can_post) {',
                            '    if (in.mode == PostedBlitMode::Off || !in.must_accelerate || ((void)in.can_post, false)) {'),
    "b1-verify-posts": ('    if (in.mode == PostedBlitMode::Verify) {\n        return BlitRoute::Verify;',
                        '    if (in.mode == PostedBlitMode::Verify) {\n        return BlitRoute::Post;'),
    "b1-verify-marks": ('    if (in.mode == PostedBlitMode::Verify) {\n        return BlitRoute::Verify;',
                        '    if (in.mode == PostedBlitMode::Verify) {\n        (void)mark_surfaces();\n        return BlitRoute::Verify;'),
    "b1-unnamed-posts": ('    return mark_surfaces() ? BlitRoute::Post : BlitRoute::CatchUp;',
                         '    return ((void)mark_surfaces(), BlitRoute::Post);'),
    "b1-marks-before-conditions": ('[[nodiscard]] constexpr BlitRoute DecidePostedBlit(const PostedBlitInputs& in, MarkSurfaces&& mark_surfaces) {\n',
                                   '[[nodiscard]] constexpr BlitRoute DecidePostedBlit(const PostedBlitInputs& in, MarkSurfaces&& mark_surfaces) {\n    const bool marked_early = mark_surfaces();\n    (void)marked_early;\n'),
    "b1-disagree-ignores-route": ('    return route == BlitRoute::Verify && !accelerated;', '    return ((void)route, true) && !accelerated;'),
    "b1-disagree-ignores-answer": ('    return route == BlitRoute::Verify && !accelerated;', '    return route == BlitRoute::Verify && ((void)accelerated, true);'),
    # B1: the posted blit line and its counters.
    "b1-line-off-printed": ("    if (mode == PostedBlitMode::Off) {\n        return {};\n    }\n    using ShaderBuildStats::Fixed;",
                            "    if (((void)PostedBlitMode::Off, false)) {\n        return {};\n    }\n    using ShaderBuildStats::Fixed;"),
    "b1-take-keeps-disagree": ("        s.disagree = take(disagree);\n        return s;\n    }\n    static void Add",
                               "        s.disagree = disagree.load(std::memory_order_relaxed);\n        return s;\n    }\n    static void Add"),
    "b1-take-keeps-play-failed": ("        s.play_failed = take(play_failed);", "        s.play_failed = play_failed.load(std::memory_order_relaxed);"),
    "b1-line-disagree-as-compared": ('", disagree " +\n                per_s(s.disagree)', '", disagree " +\n                per_s(s.compared)'),
    "b1-line-failed-as-posted": ('"), declined on the render thread " + per_s(s.play_failed)', '"), declined on the render thread " + per_s(s.posted)'),
    "b1-line-unnamed-dropped": ('" (pages not named " +\n                per_s(s.unnamed)', '" (pages not named " +\n                per_s(0 * s.unnamed)'),
    # docs/critical-path-study.md 10.129 W1 (wfi_guest_sync): the guest streamer's refusal, verify's comparison, the line.
    "w1-carry-refuses": ("    if (guest_mode != WfiGuestSyncMode::Carry && guest_sync()) {",
                         "    if (((void)guest_mode, true) && guest_sync()) {"),
    "w1-verify-carries": ("    if (guest_mode != WfiGuestSyncMode::Carry && guest_sync()) {",
                          "    if (guest_mode == WfiGuestSyncMode::Refuse && guest_sync()) {"),
    "w1-guest-as-other": ("        return WfiRefusal::GuestSync;", "        return WfiRefusal::OtherSync;"),
    "w1-guest-before-other": (
        "    if (other_sync()) {\n        return WfiRefusal::OtherSync;\n    }\n"
        "    if (guest_mode != WfiGuestSyncMode::Carry && guest_sync()) {\n        return WfiRefusal::GuestSync;\n    }",
        "    if (guest_mode != WfiGuestSyncMode::Carry && guest_sync()) {\n        return WfiRefusal::GuestSync;\n    }\n"
        "    if (other_sync()) {\n        return WfiRefusal::OtherSync;\n    }"),
    "w1-guest-asked-early": (
        "    if (accurate) {\n        return WfiRefusal::Accurate;",
        "    if (guest_mode != WfiGuestSyncMode::Carry && guest_sync()) {\n        return WfiRefusal::GuestSync;\n    }\n"
        "    if (accurate) {\n        return WfiRefusal::Accurate;"),
    "w1-compare-ignores-window": ("        if (!still_syncs(i)) {", "        if (((void)still_syncs(i), false)) {"),
    "w1-window-not-counted": ("            ++result.changed_in_window;\n", ""),
    "w1-compare-address-only": ("!(would_carry[i] == written[next])", "would_carry[i].address != written[next].address"),
    "w1-compare-ignores-extra-written": ("    result.disagree = next != written.size();", "    result.disagree = false;"),
    "w1-take-keeps-disagree": ("        s.disagree = take(disagree);\n        return s;\n    }\n    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {\n        counter.fetch_add(value, std::memory_order_relaxed);\n    }\n};\ninline WfiGuestSyncCounters",
                               "        s.disagree = disagree.load(std::memory_order_relaxed);\n        return s;\n    }\n    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {\n        counter.fetch_add(value, std::memory_order_relaxed);\n    }\n};\ninline WfiGuestSyncCounters"),
    "w1-take-keeps-carried": ("        s.carried_values = take(carried_values);", "        s.carried_values = carried_values.load(std::memory_order_relaxed);"),
    "w1-line-refuse-printed": ("    if (mode == WfiGuestSyncMode::Refuse) {\n        return {};", "    if (((void)WfiGuestSyncMode::Refuse, false)) {\n        return {};"),
    "w1-line-disagree-as-compared": ('", disagree " + per_s(s.disagree)', '", disagree " + per_s(s.compared)'),
    "w1-line-uncompared-dropped": ('(refused for another reason) " +\n                per_s(s.uncompared)',
                                   '(refused for another reason) " +\n                per_s(0 * s.uncompared)'),
    "w1-line-window-as-carried": ('", values changed in the window " + per_s(s.changed_in_window)',
                                  '", values changed in the window " + per_s(s.carried_values)'),
    "w1-render-line-guest-named-other": ('"other sync", "guest sync",', '"other sync", "other sync",'),
    # docs/critical-path-study.md 10.129 F1 (coalesced_signal_wait): the decision to skip and the line. A mutant never drops the
    # use of a parameter (-Werror): the unused one is cast to void.
    "f1-delayed-skips": ('    return mode == CoalescedSignalWaitMode::None && !fences_delayed ? CoalescedSignalRoute::Skip : CoalescedSignalRoute::CatchUp;',
                         '    return mode == CoalescedSignalWaitMode::None && ((void)fences_delayed, true) ? CoalescedSignalRoute::Skip : CoalescedSignalRoute::CatchUp;'),
    "f1-mode-ignored": ('    return mode == CoalescedSignalWaitMode::None && !fences_delayed ? CoalescedSignalRoute::Skip : CoalescedSignalRoute::CatchUp;',
                        '    return ((void)mode, true) && !fences_delayed ? CoalescedSignalRoute::Skip : CoalescedSignalRoute::CatchUp;'),
    "f1-delayed-inverted": ('    return mode == CoalescedSignalWaitMode::None && !fences_delayed ? CoalescedSignalRoute::Skip : CoalescedSignalRoute::CatchUp;',
                            '    return mode == CoalescedSignalWaitMode::None && fences_delayed ? CoalescedSignalRoute::Skip : CoalescedSignalRoute::CatchUp;'),
    "f1-catchup-skips": ('    return mode == CoalescedSignalWaitMode::None && !fences_delayed ? CoalescedSignalRoute::Skip : CoalescedSignalRoute::CatchUp;',
                         '    return mode != CoalescedSignalWaitMode::None && !fences_delayed ? CoalescedSignalRoute::Skip : CoalescedSignalRoute::CatchUp;'),
    "f1-mode-values-swapped": ('enum class CoalescedSignalWaitMode : std::uint8_t { Catchup = 0, None = 1 };',
                               'enum class CoalescedSignalWaitMode : std::uint8_t { Catchup = 1, None = 0 };'),
    "f1-line-catchup-printed": ("    if (mode == CoalescedSignalWaitMode::Catchup) {\n        return {};\n    }",
                                "    if (((void)mode, false)) {\n        return {};\n    }"),
    "f1-take-keeps-behind": ("        s.skipped_behind = take(skipped_behind);", "        s.skipped_behind = skipped_behind.load(std::memory_order_relaxed);"),
    "f1-take-keeps-skipped": ("        s.skipped = take(skipped);", "        s.skipped = skipped.load(std::memory_order_relaxed);"),
    "f1-take-keeps-kept": ("        s.kept = take(kept);", "        s.kept = kept.load(std::memory_order_relaxed);"),
    "f1-line-behind-as-skipped": ('" (R behind or carrying for " + per_s(s.skipped_behind)', '" (R behind or carrying for " + per_s(s.skipped)'),
    "f1-line-kept-as-skipped": ('"), reached R " + per_s(s.kept)', '"), reached R " + per_s(s.skipped)'),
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
    "rt-m1-early-index-conversion": (
        "facts.index_conversion = pipeline_resolved && !facts.mesh && raw_index_conversion;",
        "facts.index_conversion = (!pipeline_resolved || !facts.mesh) && raw_index_conversion;"),
    "rt-m1-mesh-limits-ignored": (
        "MeshDraw::CheckDraw(limits, {.has_task = has_task, .groups = launch.groups})",
        "MeshDraw::CheckDraw(limits, {.has_task = has_task, .groups = launch.groups ? 1u : 0u})"),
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
    "l41-posted-not-added": ("            room.regions[room.region_count++] = {address, width};", "            (void)address;"),
    "l41-seal-cross-is-defect": ("    return cause != SealCause::Cross;", "    return ((void)cause, true);"),
    "l41-seal-other-not-defect": ("    return cause != SealCause::Cross;", "    return cause != SealCause::Cross && cause != SealCause::Other;"),
    "l41-seal-take-keeps": ("            s.samples_seals_posted[i] = take(samples_seals_posted[i]);", "            s.samples_seals_posted[i] = samples_seals_posted[i].load(std::memory_order_relaxed);"),
    "l41-seal-line-reset-as-slices": ("std::to_string(at(SealCause::Reset)) + \", other \"", "std::to_string(at(SealCause::Slices)) + \", other \""),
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
    "b5-kind-aliased": ('EndConditionalRendering, FragmentBarrier, CarriedOnly, WaitForIdle };', 'EndConditionalRendering, FragmentBarrier = EndConditionalRendering, CarriedOnly, WaitForIdle };'),
    # PD2-E5-M1: macro_query_reads=stale.
    "wfi-destination-marked-as-written": (
        "inline constexpr auto WfiDestinationOperation = Operation::DoNothing;",
        "inline constexpr auto WfiDestinationOperation = Operation::MarkAsWritten;"),
    "wfi-no-detach": (
        "    SCOPE_EXIT { detach(); };\n    prepare();",
        "    (void)detach;\n    prepare();"),
    "wfi-done-early": (
        "    carry();\n    replay();\n    sync();\n    barrier();\n    done();",
        "    done();\n    carry();\n    replay();\n    sync();\n    barrier();"),
    "wfi-budget-recharges-the-same-tail": (
        "            --room.packets;\n            room.tail_has_report = false;",
        "            --room.packets;"),
    "wfi-budget-ignores-refresh": (
        "bool TryReserveWfi() const noexcept {\n        return valid && !needs_refresh && room.packets > Margin;",
        "bool TryReserveWfi() const noexcept {\n        return valid && room.packets > Margin;"),
    "wfi-pages-ignore-crossing": (
        "const auto last = (*address + width - 1) & ~(PageSize - 1);",
        "const auto last = first;"),
    "wfi-page-limit-before-deduplication": (
        """            if (pages.contains(page)) {
                continue;
            }
            if (pages.size() == MaxPages) {""",
        """            if (pages.size() == MaxPages) {"""),
    "wfi-miss-ignores-range-end": (
        "return address < target.end && size <= target.end - address ? &target : nullptr;",
        "return (void(size), address < target.end) ? &target : nullptr;"),
    "wfi-miss-releases-snapshot": ("        packet.sync_missed_pin = true;", "        (void)packet;"),
    "wfi-miss-does-not-halt": (
        "        RenderThread::PublishFatalHalt();\n        miss();\n        RenderThread::ThrowIfFatalHalt();",
        "        miss();"),
    "wfi-retention-loses-the-second-reference": (
        "            ++entries[target.handle].active_wfi_refs;",
        "            entries[target.handle].active_wfi_refs = 1;"),
    "wfi-retention-ignores-incomplete-tick": (
        "entry.pending_delete_packet == 0 && is_free(entry.max_gpu_tick))",
        "entry.pending_delete_packet == 0 && (void(is_free), true))"),
    "wfi-retention-ignores-join-tick": (
        "entry.pending_delete_packet = 0;\n                entry.max_gpu_tick = (std::max)(entry.max_gpu_tick, tick);",
        "entry.pending_delete_packet = 0;\n                (void)tick;"),
    "wfi-retention-ignores-pending-join": (
        "return entry.active_wfi_refs == 0 && entry.pending_delete_packet == 0 && is_free(entry.max_gpu_tick);",
        "return entry.active_wfi_refs == 0 && is_free(entry.max_gpu_tick);"),
    "wfi-ignores-tfb-history": (
        "if (tfb_enabled || tfb_active_since_wfi) {",
        "if (tfb_enabled || (void(tfb_active_since_wfi), false)) {"),
    "wfi-r-touches-tfb": ("    const PostedWfiScope wfi;\n    carry();", "    carry();"),
    "wfi-sync-seal-allowed-outside-wfi": (
        "!(posted_wfi && cause == SealCause::Sync)", "!(void(posted_wfi), cause == SealCause::Sync)"),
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
    "mq-ignores-fatal-halt": (
        "return stale && !in.fatal_halt ? MacroQueryReadVerdict::StaleHit",
        "return stale ? MacroQueryReadVerdict::StaleHit"),
    "mq-scope-not-restored": ("        armed = saved;", "        armed = false;"),
    "mq-scope-never-armed": ("    MacroQueryReadScope() noexcept : saved{armed} {\n        armed = true;", "    MacroQueryReadScope() noexcept : saved{armed} {"),
    "mq-scope-global": ("static inline thread_local bool armed{false};", "static inline bool armed{false};"),
    # docs/critical-path-study.md 10.125 P1: exact_query_flush and payload_query_on_engine.
    "eqf-ignores-image": ("probe.rt_marking_uncertain() || probe.any_image() || probe.any_render_target()))",
                          "probe.rt_marking_uncertain() || probe.any_render_target()))"),
    "eqf-ignores-render-target": ("probe.rt_marking_uncertain() || probe.any_image() || probe.any_render_target()))",
                                  "probe.rt_marking_uncertain() || probe.any_image()))"),
    "eqf-ignores-uncertain": ("probe.rt_marking_uncertain() || probe.any_image() || probe.any_render_target()))",
                              "probe.any_image() || probe.any_render_target()))"),
    "eqf-ignores-posted-query": ("        if (probe.pending_posted_query()) {", "        if (false) {"),
    "eqf-ignores-active-query": ("        if (probe.active_query()) {", "        if (false) {"),
    "eqf-ignores-render-thread": ("!in.render_thread_on || !in.on_lender || in.on_render || in.fatal_halt",
                                  "!in.on_lender || in.on_render || in.fatal_halt"),
    "eqf-ignores-lender": ("!in.render_thread_on || !in.on_lender || in.on_render || in.fatal_halt",
                           "!in.render_thread_on || in.on_render || in.fatal_halt"),
    "eqf-ignores-on-render": ("!in.render_thread_on || !in.on_lender || in.on_render || in.fatal_halt",
                              "!in.render_thread_on || !in.on_lender || in.fatal_halt"),
    "eqf-ignores-fatal-halt": ("!in.render_thread_on || !in.on_lender || in.on_render || in.fatal_halt",
                               "!in.render_thread_on || !in.on_lender || in.on_render"),
    "eqf-ask-buffer-as-clean": ("return {ExactFlushVerdict::AskBuffer, ExactFlushReason::None};",
                                "return {ExactFlushVerdict::Clean, ExactFlushReason::None};"),
    "pqw-played-not-strict": ("if (packet[w & Mask] > played) {", "if (packet[w & Mask] >= played) {"),
    "pqw-wide-range-not-pending": ("        if (last - first >= WideWords) {\n            return true;",
                                   "        if (last - first >= WideWords) {\n            return false;"),
    "poe-ignores-fence": ("in.payload || in.fence || in.query_ordering_accurate", "in.payload || in.query_ordering_accurate"),
    "poe-ignores-pending": ("probe.pending_posted_query() || probe.active_query());", "probe.active_query());"),
    "qf-take-keeps-clean": ("s.exact_flush_clean = take(exact_flush_clean);",
                            "s.exact_flush_clean = exact_flush_clean.load(std::memory_order_relaxed);"),
    "qf-line-clean-as-payload": ('line += ": exact flush clean " + per_second(c.exact_flush_clean) + ", uncovered " +',
                                 'line += ": exact flush clean " + per_second(c.payload_reports_on_e) + ", uncovered " +'),
    # docs/critical-path-study.md 10.133 P1-B1: on skips only what verify compares; the candidates said by route.
    "eqf-on-skips-wide": ("    if (size > ExactFlushComparedBytes) {", "    if (verify && size > ExactFlushComparedBytes) {"),
    "eqf-verify-compares-wide": ("    if (size > ExactFlushComparedBytes) {", "    if (!verify && size > ExactFlushComparedBytes) {"),
    "eqf-uncovered-not-candidate": ("candidates += route == ExactFlushRoute::Compare || route == ExactFlushRoute::Uncovered;",
                                    "candidates += route == ExactFlushRoute::Compare;"),
    "qf-take-keeps-uncovered": ("s.exact_flush_uncovered = take(exact_flush_uncovered);",
                                "s.exact_flush_uncovered = exact_flush_uncovered.load(std::memory_order_relaxed);"),
    "qf-line-verify-uncovered-unsaid": ('" (compared " + per_second(c.exact_flush_compared) + ", uncovered " +\n                    per_second(c.exact_flush_uncovered)',
                                        '" (compared " + per_second(c.exact_flush_compared) + ", uncovered " +\n                    per_second(0)'),
    "qf-line-payload-inactive-unsaid": ('+ payload_name + ": inactive (exact_query_flush=off)";', '+ payload_name;'),
    # docs/critical-path-study.md 10.133 P1-B1: payload_query_on_engine=verify.
    "poe-verify-runs-on-engine": ("    return mode == PayloadOnEngineMode::Verify ? PayloadRoute::Verify : PayloadRoute::OnEngine;",
                                  "    return PayloadRoute::OnEngine;"),
    "poe-off-routes-on-engine": ("    if (!decided || mode == PayloadOnEngineMode::Off) {", "    if (!decided) {"),
    "poe-resolve-ignores-exact-off": ("    if (exact == ExactQueryFlushMode::Off) {\n        return {PayloadOnEngineMode::Off, PayloadInactive::ExactOff};",
                                      "    if (((void)exact, false)) {\n        return {PayloadOnEngineMode::Off, PayloadInactive::ExactOff};"),
    "poe-resolve-ignores-render-thread": ("    if (!render_thread_on) {\n        return {PayloadOnEngineMode::Off, PayloadInactive::RenderThread};",
                                          "    if (((void)render_thread_on, false)) {\n        return {PayloadOnEngineMode::Off, PayloadInactive::RenderThread};"),
    "poe-active-under-exact-verify": ("    if (exact == ExactQueryFlushMode::Verify) {\n        return {PayloadOnEngineMode::Off, PayloadInactive::ExactVerify};",
                                      "    if (false) {\n        return {PayloadOnEngineMode::Off, PayloadInactive::ExactVerify};"),
    "qf-take-keeps-payload-disagree": ("s.payload_verify_disagree = take(payload_verify_disagree);",
                                       "s.payload_verify_disagree = payload_verify_disagree.load(std::memory_order_relaxed);"),
    "qf-line-payload-verify-as-on": ('", disagree " + std::to_string(c.payload_verify_disagree)', '", disagree " + std::to_string(c.payload_reports_on_e)'),
    "mq-take-keeps-stale": ("s.macro_query_reads_stale = take(macro_query_reads_stale);", "s.macro_query_reads_stale = macro_query_reads_stale.load(std::memory_order_relaxed);"),
    "mq-line-segments-as-calls": ("per_second(c.rt_mark_calls) + \" (segments translated \" +\n           per_second(c.rt_mark_segments)", "per_second(c.rt_mark_calls) + \" (segments translated \" +\n           per_second(c.rt_mark_calls)"),
    "mq-line-inactive-says-nothing": ("    if (!render_thread_on) {\n        return \"; macro_query_reads=stale: inactive (render_thread is not on)\";\n    }", "    (void)render_thread_on;\n"),
    # PD2-E5-B2 + PD2-SYNC-DIRTY: the samples room posted clears, reports and resets may use.
    "budget-valid-ignored-step": ('        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;', "        return !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;"),
    "budget-valid-ignored-query": ('        return !valid || needs_refresh || room.packets <= Margin || room.reports <= Margin;', "        return needs_refresh || room.packets <= Margin || room.reports <= Margin;"),
    "budget-step-ignores-packets": ('        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;', "        return valid && !needs_refresh && room.slices > Margin && room.bank_slots > Margin;"),
    "budget-step-ignores-slices": ('        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;', "        return valid && !needs_refresh && room.packets > Margin && room.bank_slots > Margin;"),
    "budget-step-ignores-banks": ('        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;', "        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin;"),
    "budget-step-packets-not-strict": ('        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;', "        return valid && !needs_refresh && room.packets >= Margin && room.slices > Margin && room.bank_slots > Margin;"),
    "budget-step-slices-not-strict": ('        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;', "        return valid && !needs_refresh && room.packets > Margin && room.slices >= Margin && room.bank_slots > Margin;"),
    "budget-step-banks-not-strict": ('        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;', "        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots >= Margin;"),
    "budget-step-keeps-slot": ("        --room.slices;\n        --room.bank_slots;\n        room.last_is_zeroing = false;", "        --room.slices;\n        room.last_is_zeroing = false;"),
    "budget-step-keeps-slice": ("        --room.slices;\n        --room.bank_slots;\n        room.last_is_zeroing = false;", "        --room.bank_slots;\n        room.last_is_zeroing = false;"),
    "budget-query-ignores-reports": ('        return !valid || needs_refresh || room.packets <= Margin || room.reports <= Margin;', "        return !valid || needs_refresh || room.packets <= Margin;"),
    "budget-query-ignores-packets": ('        return !valid || needs_refresh || room.packets <= Margin || room.reports <= Margin;', "        return !valid || needs_refresh || room.reports <= Margin;"),
    "budget-query-keeps-packet": ("        if (last_query_spent_packet) {\n            --room.packets;\n        }", "        if (last_query_spent_packet) {\n        }"),
    "budget-reset-ignores-packets": ('        if (!valid || needs_refresh || room.packets <= Margin) {\n            return false;\n        }\n        if (!room.tail_has_report) {', "        if (!valid || needs_refresh) {\n            return false;\n        }\n        if (!room.tail_has_report) {"),
    "budget-reset-ignores-slices": ("        if (room.slices <= Margin) {\n            return false;\n        }\n        --room.slices;", "        --room.slices;"),
    "budget-reset-not-strict": ("        if (room.slices <= Margin) {\n            return false;\n        }\n        --room.slices;", "        if (room.slices < Margin) {\n            return false;\n        }\n        --room.slices;"),
    "budget-reset-not-taken": ("        if (room.slices <= Margin) {\n            return false;\n        }\n        --room.slices;\n", "        if (room.slices <= Margin) {\n            return false;\n        }\n"),
    "l41-unknown-as-known": ('        return !room.regions_known || room.regions_overflow || MayCross(address, width);', "        return room.regions_overflow || MayCross(address, width);"),
    "l41-overflow-ignored": ('        return !room.regions_known || room.regions_overflow || MayCross(address, width);', "        return !room.regions_known || MayCross(address, width);"),
    "l41-always-a-packet": ('        return !room.regions_known || room.regions_overflow || MayCross(address, width);', "        return ((void)address, (void)width, true);"),
    "l41-overflow-not-marked": ("            } else {\n                room.regions_overflow = true;\n            }\n        }\n        return true;", "            }\n        }\n        return true;"),
    "l41-caught-up-ignored": ('        if (!caught_up) {\n            needs_refresh = needs_refresh || foreign;\n            return;\n        }\n', '        (void)caught_up;\n'),
    "l41-refresh-when-invalid": ("        if (!valid) {\n            return;\n        }\n        const bool foreign", "        const bool foreign"),
    # PD2-SYNC-DIRTY (32.65 2.2, 32.67): refresh on demand, the count of unbudgeted mutations, the reset's prediction.
    "sd-refresh-always": ("        if (needs_refresh || foreign) {\n            Refresh(pressure(true));", "        if (true) {\n            Refresh(pressure(true));"),
    "sd-needs-refresh-ignored": ("        if (needs_refresh || foreign) {\n            Refresh(pressure(true));", "        if (foreign) {\n            Refresh(pressure(true));"),
    "sd-foreign-ignored": ('        const bool foreign = unbudgeted_mutations != room.unbudgeted_mutations;', '        const bool foreign = ((void)unbudgeted_mutations, false);'),
    "sd-foreign-behind-not-raised": ("            needs_refresh = needs_refresh || foreign;\n", "            (void)foreign;\n"),
    "sd-refresh-keeps-flag": ("        valid = true;\n        needs_refresh = false;\n    }", "        valid = true;\n    }"),
    "sd-markcaughtup-no-flag": ("        valid = true;\n        needs_refresh = true;\n    }", "        valid = true;\n    }"),
    "sd-step-no-retire-read": ("        if (!HasStepRoom() && valid && caught_up) {", "        if (false) {"),
    "sd-step-needs-refresh-ignored": ('        return valid && !needs_refresh && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;', "        return valid && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin;"),
    "sd-discard-not-restored": ("            room.slices = Samples::MaxSlices; // Discard: the Ledger starts its tail again\n", ""),
    "sd-discard-restores-too-much": ("            room.slices = Samples::MaxSlices; // Discard", "            room.slices = Samples::MaxSlices + 1; // Discard"),
    "sd-already-zero-spends": ("        if (room.last_is_zeroing) {\n            return true; // AlreadyZero: no step\n        }\n", ""),
    "sd-zeroing-not-recorded": ("        --room.slices;\n        room.last_is_zeroing = true;", "        --room.slices;"),
    "sd-step-keeps-zeroing": ("        --room.bank_slots;\n        room.last_is_zeroing = false;\n        return true;\n    }", "        --room.bank_slots;\n        return true;\n    }"),
    "sd-query-keeps-zeroing": ("        room.tail_has_report = true;\n        room.last_is_zeroing = false;", "        room.tail_has_report = true;"),
    "sd-query-tail-not-set": ("        room.tail_has_report = true;\n        room.last_is_zeroing = false;", "        room.last_is_zeroing = false;"),
    "sd-region-duplicated": ("        if (!HasRegion(address, width)) {", "        if (true) {"),
    "sd-reset-no-read-when-failing": ("        if (ResetWouldFail() && valid && caught_up) {", "        if (false) {"),
    "sd-query-no-read-when-sealing": ("        if ((QueryWouldFail() || MaySeal(address, width)) && valid && caught_up) {", "        if (QueryWouldFail() && valid && caught_up) {"),
    "sd-pack-empty-keeps-count": ("        out.count = 0;\n        out.overflow = false;\n        out.seed = false;", "        out.overflow = false;\n        out.seed = false;"),
    "sd-pack-empty-keeps-overflow": ("        out.overflow = false;\n        out.seed = false;\n        out.raised = {};\n        return;", "        out.seed = false;\n        out.raised = {};\n        return;"),
    "sd-pack-empty-keeps-seed": ("        out.seed = false;\n        out.raised = {};\n        return;", "        out.raised = {};\n        return;"),
    "sd-pack-empty-keeps-raised": ("        out.seed = false;\n        out.raised = {};\n        return;", "        out.seed = false;\n        return;"),
    "sd-pack-empty-ignores-seed": ("    if (!seed && written.Count() == 0) {", "    if (written.Count() == 0) {"),
    "sd-sync-ignores-caught-up": ('    return !(r_was_caught_up && synced_at_catchup', '    return !(((void)r_was_caught_up, true) && synced_at_catchup'),
    "sd-sync-ignores-synced": ('r_was_caught_up && synced_at_catchup && same_bound', 'r_was_caught_up && ((void)synced_at_catchup, true) && same_bound'),
    "sd-sync-ignores-bound": ('synced_at_catchup && same_bound && same_epoch', 'synced_at_catchup && ((void)same_bound, true) && same_epoch'),
    "sd-sync-ignores-epoch": ('same_bound && same_epoch && !need_seed', 'same_bound && ((void)same_epoch, true) && !need_seed'),
    "sd-sync-ignores-seed": ('same_epoch && !need_seed && !hle_writing', 'same_epoch && ((void)need_seed, true) && !hle_writing'),
    "sd-sync-ignores-hle": ('!need_seed && !hle_writing &&', '!need_seed && ((void)hle_writing, true) &&'),
    "sd-sync-ignores-written": ('written_count == 0 && !any_forwarded_flag', '((void)written_count, true) && !any_forwarded_flag'),
    "sd-sync-ignores-forwarded": ('written_count == 0 && !any_forwarded_flag', 'written_count == 0 && ((void)any_forwarded_flag, true)'),
    "rt-memo-hits-not-taken": ("s.rt_mark_range_hits = take(rt_mark_range_hits);", "s.rt_mark_range_hits = rt_mark_range_hits.load(std::memory_order_relaxed);"),
    "rt-memo-collisions-as-hits": ("\", cache collisions \" + per_second(c.rt_mark_range_collisions)", "\", cache collisions \" + per_second(c.rt_mark_range_hits)"),
    "rt-memo-resets-not-printed": ("\", generation resets \" + per_second(c.rt_mark_range_gen_resets) + \")\";", "\")\";"),
    "carry-full-early": ('        return count == Capacity;\n    }\n    [[nodiscard]] std::size_t Size()', '        return count == Capacity - 1;\n    }\n    [[nodiscard]] std::size_t Size()'),
    "carry-takeall-keeps-source": ('            out.ops[i] = ops[i];\n        }\n        count = 0;', '            out.ops[i] = ops[i];\n        }'),
    "carry-takeall-reversed": ('            out.ops[i] = ops[i];\n        }\n        count = 0;', '            out.ops[i] = ops[count - 1 - i];\n        }\n        count = 0;'),
    "carry-takeall-partial": ('        out.count = count;\n        for (std::size_t i = 0; i < count; ++i) {', '        out.count = count;\n        for (std::size_t i = 0; i + 1 < count; ++i) {'),
    "carry-drain-no-guard-check": ('        if (draining_guard) {\n            reentry_counter.fetch_add(1, std::memory_order_relaxed);\n            return 0;\n        }\n', '        (void)reentry_counter;\n'),
    "carry-drain-no-count": ('            reentry_counter.fetch_add(1, std::memory_order_relaxed);\n            return 0;', '            (void)reentry_counter;\n            return 0;'),
    "carry-drain-guard-stays": ('            ~Guard() {\n                flag = false;\n            }', '            ~Guard() {\n            }'),
    "carry-drain-late-clear": ('        CarriedQueue local;\n        TakeAll(local);\n        for (std::size_t i = 0; i < local.count; ++i) {\n            execute(local.ops[i]);\n        }\n        return local.count;', '        CarriedQueue local = *this;\n        for (std::size_t i = 0; i < local.count; ++i) {\n            execute(local.ops[i]);\n        }\n        count = 0;\n        return local.count;'),
    "carry-drain-reverse-order": ('            execute(local.ops[i]);', '            execute(local.ops[local.count - 1 - i]);'),
    "carry-catchup-drain-in-wait": ('    if (!r_was_caught_up) {\n        wait();\n    }\n    if (carried_pending) {\n        drain();\n    }', '    if (!r_was_caught_up) {\n        wait();\n        if (carried_pending) {\n            drain();\n        }\n    }'),
    "carry-catchup-drain-after-sync": ('    if (carried_pending) {\n        drain();\n    }\n    sync();\n    mark();', '    sync();\n    if (carried_pending) {\n        drain();\n    }\n    mark();'),
    "carry-catchup-drain-ignored": ('    if (carried_pending) {\n        drain();\n    }', '    if (false && carried_pending) {\n        drain();\n    }'),
    "carry-catchup-wait-ignored": ('    if (!r_was_caught_up) {\n        wait();\n    }\n    if (carried_pending)', '    if (false && !r_was_caught_up) {\n        wait();\n    }\n    if (carried_pending)'),
    "carry-unplayed-ignores-carried": ('    return !r_caught_up || !carried_pending_empty;', '    return !r_caught_up || ((void)carried_pending_empty, false);'),
    "carry-unplayed-ignores-r": ('    return !r_caught_up || !carried_pending_empty;', '    return ((void)r_caught_up, false) || !carried_pending_empty;'),
    "bc1-d11-packets-not-taken": (
        "            s.carried_packets[i] = take(carried_packets[i]);",
        "            s.carried_packets[i] = carried_packets[i].load(std::memory_order_relaxed);"),
    "bc1-d11-drain-packets-as-idle": (
        '", drain " + carried_packets(RenderThread::CarriedFlush::Drain)',
        '", drain " + carried_packets(RenderThread::CarriedFlush::Idle)'),
    "carry-alone-not-taken": ('s.carried_alone = take(carried_alone);', 's.carried_alone = carried_alone.load(std::memory_order_relaxed);'),
    "carry-in-draws-not-taken": ('s.carried_in_draws = take(carried_in_draws);', 's.carried_in_draws = carried_in_draws.load(std::memory_order_relaxed);'),
    "carry-drained-lost": ('s.carried_drained_on_e = take(carried_drained_on_e);', '(void)take(carried_drained_on_e);'),
    "carry-line-alone-as-other": ('", alone " + per_second(c.carried_alone)', '", alone " + per_second(c.carried_in_other)'),
    "carry-line-reentries-dropped": ('", drain re-entries " + per_second(c.carried_drain_reentries) +', '"" +'),
    "sd-skipped-not-taken": ("s.sync_view_skipped = take(sync_view_skipped);", "s.sync_view_skipped = sync_view_skipped.load(std::memory_order_relaxed);"),
    "sd-no-packet-not-printed": ('"; reports without packet " +\n           Fixed(seconds > 0.0 ? static_cast<double>(c.samples_reports_no_packet) / seconds : 0.0, 0) + "/s";', '"";'),}


RT_HEADER = ROOT / "src/video_core/render_thread.h"
RT_MUTATIONS = {
    "bc1-b5-no-halt-on-carry-failure": ("        PublishFatalHalt();\n        throw;", "        throw;"),
    "bc1-b5-plays-after-halt": (
        "            if (fatal_halt.load(std::memory_order_acquire)) [[unlikely]] {",
        "            if (false) {"),
    "bc1-b5-front-ignores-halt-after-posted": (
        "        waited = wait_posted() || waited;\n        ThrowIfFatalHalt();",
        "        waited = wait_posted() || waited;"),
    "bc1-b5-front-ignores-halt-during-pending": (
        "            ThrowIfFatalHalt();\n            if (spins == 0)",
        "            if (spins == 0)"),
}

if __name__ == "__main__":
    names = sys.argv[1:]
    rt_names = [name for name in names if name in RT_MUTATIONS]
    view_names = [name for name in names if name not in RT_MUTATIONS]
    status = 0
    if not names or view_names:
        status = header_mutants.main(ROOT, HEADER, "video_core/render_view.h", TEST, "[render-view]", MUTATIONS,
                                     OUT, "render-view mutants", view_names)
    if status == 0 and (not names or rt_names):
        status = header_mutants.main(ROOT, RT_HEADER, "video_core/render_thread.h", TEST, "[bc1-b5]", RT_MUTATIONS,
                                     OUT.parent / (OUT.name + "-halt"), "render-thread halt mutants", rt_names)
    sys.exit(status)
