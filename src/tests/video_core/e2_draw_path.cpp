// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.31 (E2-1): the pure parts of video_core/e2_draw_path.h, the real header. The engine, the
// draw state and the GPU memory are models here (Maxwell3D and the memory manager do not build in tools/frame-stats-harness);
// the rasterizer instantiates the same templates with the real types.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/e2_draw_path.h"
#include "video_core/engines/const_buffer_info.h"

namespace E2 = VideoCommon::E2DrawPath;

TEST_CASE("e2_draw_path: the modes, what each turns on and their names", "[e2-draw-path]") {
    CHECK_FALSE(E2::CompactState(E2::Mode::Off));
    CHECK(E2::CompactState(E2::Mode::State));
    CHECK(E2::CompactState(E2::Mode::SingleLock));
    CHECK_FALSE(E2::SingleBufferLock(E2::Mode::Off));
    CHECK_FALSE(E2::SingleBufferLock(E2::Mode::State));
    CHECK(E2::SingleBufferLock(E2::Mode::SingleLock));
    CHECK(std::string{E2::Name(E2::Mode::Off)} == "off");
    CHECK(std::string{E2::Name(E2::Mode::State)} == "e2-1-state");
    CHECK(std::string{E2::Name(E2::Mode::SingleLock)} == "e2-1");
    // The values of the policy's mode indices (core/policy_registry.h E2DrawPath).
    CHECK(static_cast<int>(E2::Mode::Off) == 0);
    CHECK(static_cast<int>(E2::Mode::State) == 1);
    CHECK(static_cast<int>(E2::Mode::SingleLock) == 2);
}

TEST_CASE("e2_draw_path: the Render thread line part, empty with off, inactive without the render thread",
          "[e2-draw-path]") {
    E2::Counters counters;
    E2::Counters::Add(counters.compact_packets, 20);
    E2::Counters::Add(counters.mask_fills, 10);
    E2::Counters::Add(counters.mask_visits, 6);
    E2::Counters::Add(counters.mask_full, 2);
    E2::Counters::Add(counters.pointer_reads, 40);
    E2::Counters::Add(counters.word_reads, 4);
    E2::Counters::Add(counters.single_locks, 8);
    E2::Counters::Add(counters.relocks, 2);
    const E2::Snapshot window = counters.Take();
    CHECK(E2::FormatLine(window, 2.0, E2::Mode::Off, true).empty());
    CHECK(E2::FormatLine(window, 2.0, E2::Mode::State, false) ==
          "; e2_draw_path=e2-1-state: inactive (render_thread is not on)");
    CHECK(E2::FormatLine(window, 2.0, E2::Mode::State, true) ==
          "; e2_draw_path=e2-1-state: topology-only packets 10/s, cbuf mask fills 5/s (bindings visited 3/s, full "
          "compares for a bind outside the mask 1/s), handle words by page pointer 20/s, by word 2/s");
    CHECK(E2::FormatLine(window, 2.0, E2::Mode::SingleLock, true) ==
          "; e2_draw_path=e2-1: topology-only packets 10/s, cbuf mask fills 5/s (bindings visited 3/s, full "
          "compares for a bind outside the mask 1/s), handle words by page pointer 20/s, by word 2/s, draws under one "
          "buffer lock 4/s (relocked 1/s)");
    // Taken: the next window starts at zero and still says its zeros.
    const E2::Snapshot next = counters.Take();
    CHECK(next.compact_packets == 0);
    CHECK(next.relocks == 0);
    CHECK(E2::FormatLine(next, 1.0, E2::Mode::State, true).find("topology-only packets 0/s") != std::string::npos);
}

namespace {
// The real binding record; the stage array is a model of Maxwell3D::State (5 stages of 32 bindings, as Regs has).
constexpr std::size_t kStages = 5;
constexpr std::size_t kSlots = 32;
struct StageModel {
    std::array<Tegra::Engines::ConstBufferInfo, kSlots> const_buffers{};
};
using StagesModel = std::array<StageModel, kStages>;
struct ChangeModel {
    std::size_t stage;
    std::size_t index;
    Tegra::Engines::ConstBufferInfo info;
};
using Mask = E2::CbufDirtyMask<kStages, kSlots>;

/// The bind funnel's model: the mask is noted, then the binding written (Maxwell3D::ProcessCBBind's order).
void Bind(Mask& mask, StagesModel& stages, std::size_t stage, std::size_t slot, GPUVAddr address, u32 size, bool enabled) {
    mask.Note(stage, slot);
    stages[stage].const_buffers[slot] = {address, size, enabled};
}

/// The compare of every binding that FillStages makes with e2_draw_path=off (vk_rasterizer.cpp), as the reference.
std::vector<ChangeModel> FullCompare(const StagesModel& now, StagesModel& sent) {
    std::vector<ChangeModel> out;
    for (std::size_t stage = 0; stage < kStages; ++stage) {
        for (std::size_t index = 0; index < kSlots; ++index) {
            const auto& info = now[stage].const_buffers[index];
            auto& last = sent[stage].const_buffers[index];
            if (info.address != last.address || info.size != last.size || info.enabled != last.enabled) {
                out.push_back({stage, index, info});
                last = info;
            }
        }
    }
    return out;
}

std::vector<ChangeModel> FromMask(Mask& mask, const StagesModel& now, StagesModel& sent, std::uint32_t& visits) {
    std::array<ChangeModel, kStages * kSlots> changes{};
    const std::uint32_t count = E2::DeltaFromMask(
        mask, now, sent, changes,
        [](std::size_t stage, std::size_t index, const Tegra::Engines::ConstBufferInfo& info) {
            return ChangeModel{stage, index, info};
        },
        visits);
    return {changes.begin(), changes.begin() + count};
}

bool Same(const std::vector<ChangeModel>& a, const std::vector<ChangeModel>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].stage != b[i].stage || a[i].index != b[i].index || a[i].info.address != b[i].info.address ||
            a[i].info.size != b[i].info.size || a[i].info.enabled != b[i].info.enabled) {
            return false;
        }
    }
    return true;
}
} // namespace

TEST_CASE("e2_draw_path: the cbuf dirty mask visits each noted binding once, gives the full compare's delta and clears",
          "[e2-draw-path]") {
    Mask mask;
    StagesModel stages{};
    StagesModel sent_mask{};
    StagesModel sent_full{};
    CHECK(mask.Empty());
    // No bind: nothing visited, nothing sent.
    std::uint32_t visits = 99;
    CHECK(FromMask(mask, stages, sent_mask, visits).empty());
    CHECK(visits == 0);

    // Binds on several stages and slots (the last stage and slot included), one binding bound twice, one bound to the
    // value it already had (visited, not sent).
    Bind(mask, stages, 0, 0, 0x1000, 0x100, true);
    Bind(mask, stages, 0, 17, 0x2000, 0x200, true);
    Bind(mask, stages, 3, 5, 0x3000, 0x300, true);
    Bind(mask, stages, 4, 31, 0x4000, 0x400, true);
    Bind(mask, stages, 0, 17, 0x2100, 0x210, true); // the same binding again: one visit, the last value
    Bind(mask, stages, 2, 9, 0, 0, false);           // equal to what was sent (zero): visited, no change
    CHECK_FALSE(mask.Empty());
    CHECK(mask.Bits(0) == ((1u << 0) | (1u << 17)));
    CHECK(mask.Bits(4) == (1u << 31));
    const auto expected = FullCompare(stages, sent_full);
    const auto got = FromMask(mask, stages, sent_mask, visits);
    CHECK(visits == 5);
    REQUIRE(got.size() == 4);
    CHECK(Same(got, expected));
    CHECK(got[1].stage == 0);
    CHECK(got[1].index == 17);
    CHECK(got[1].info.address == 0x2100);
    CHECK(got[3].stage == 4);
    CHECK(got[3].index == 31);
    // The mask cleared, and what was sent is the engine's state.
    CHECK(mask.Empty());
    for (std::size_t stage = 0; stage < kStages; ++stage) {
        CHECK(mask.Bits(stage) == 0);
        for (std::size_t slot = 0; slot < kSlots; ++slot) {
            CHECK(sent_mask[stage].const_buffers[slot].address == stages[stage].const_buffers[slot].address);
            CHECK(sent_mask[stage].const_buffers[slot].size == stages[stage].const_buffers[slot].size);
            CHECK(sent_mask[stage].const_buffers[slot].enabled == stages[stage].const_buffers[slot].enabled);
        }
    }
    // The next packet with no bind: zero visits, zero changes.
    CHECK(FromMask(mask, stages, sent_mask, visits).empty());
    CHECK(visits == 0);

    // A disable of a bound binding is a change; a rebind of an untouched one after it, too.
    Bind(mask, stages, 3, 5, 0x3000, 0x300, false);
    Bind(mask, stages, 1, 2, 0x5000, 0x10, true);
    CHECK(Same(FromMask(mask, stages, sent_mask, visits), FullCompare(stages, sent_full)));
    CHECK(visits == 2);
}

TEST_CASE("e2_draw_path: a bind the mask cannot name is remembered as outside until cleared", "[e2-draw-path]") {
    Mask mask;
    mask.Note(kStages, 0); // an HLE bind group index past the stages
    CHECK(mask.Outside());
    CHECK_FALSE(mask.Empty());
    mask.Note(1, kSlots);
    CHECK(mask.Outside());
    for (std::size_t stage = 0; stage < kStages; ++stage) {
        CHECK(mask.Bits(stage) == 0); // no bit was set for either
    }
    mask.Note(1, 3);
    CHECK(mask.Bits(1) == (1u << 3));
    mask.Clear();
    CHECK_FALSE(mask.Outside());
    CHECK(mask.Empty());
}
