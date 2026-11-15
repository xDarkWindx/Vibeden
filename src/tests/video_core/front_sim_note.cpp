// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// MD-0 (docs/draw-path-plan.md 14.1): video_core/engines/front_sim_note.h, what the front notes about the guest memory an
// executable 3D entry writes, for EVERY executable 3D method, listed here by hand from Maxwell3D::IsMethodExecutable.
// Run by tools/cq-harness (its mutants.py) and by tests.exe.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/engines/front_sim_note.h"

namespace Tegra::Engines {
namespace {
namespace M = VideoCommon::MacroReadSim;

constexpr u64 Page = 0x1'2000'0000; // above 4 GiB: the high register counts
constexpr u32 Cb = MAXWELL3D_REG_INDEX(const_buffer.buffer);

using Regs = std::array<u32, Maxwell3D::Regs::NUM_REGS>;

Regs MakeRegs() {
    Regs regs{};
    regs[MAXWELL3D_REG_INDEX(const_buffer.address_high)] = static_cast<u32>(Page >> 32);
    regs[MAXWELL3D_REG_INDEX(const_buffer.address_low)] = static_cast<u32>(Page);
    regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] = 0x40;
    regs[MAXWELL3D_REG_INDEX(report_semaphore.address_high)] = static_cast<u32>(Page >> 32);
    regs[MAXWELL3D_REG_INDEX(report_semaphore.address_low)] = static_cast<u32>(Page) + 0x800;
    return regs;
}

/// A simulation with a snapshot of the page of `Page` at 100 (the report address is in it too), `method` noted at 200
/// with `words` words, then a read of `read_words` words at `address` at 300.
M::Reason ReadAfter(const Regs& regs, u32 method, u32 words, u64 address, u64 read_words, M::Simulation& sim) {
    sim.OnRead(Page, 1, 100);
    FrontSimNote::NoteSentMethod(sim, regs.data(), method, words, 200);
    return sim.OnRead(address, read_words, 300);
}
/// The methods of Maxwell3D::IsMethodExecutable that the draw manager handles: a draw. A draw changes no read: it only
/// shows in the combination of the hit.
const std::array<u32, 20>& Draws() {
    static const std::array<u32, 20> draws{
        MAXWELL3D_REG_INDEX(draw.begin),
        MAXWELL3D_REG_INDEX(draw.end),
        MAXWELL3D_REG_INDEX(vertex_buffer.first),
        MAXWELL3D_REG_INDEX(vertex_buffer.count),
        MAXWELL3D_REG_INDEX(index_buffer.first),
        MAXWELL3D_REG_INDEX(index_buffer.count),
        MAXWELL3D_REG_INDEX(draw_inline_index),
        MAXWELL3D_REG_INDEX(index_buffer32_subsequent),
        MAXWELL3D_REG_INDEX(index_buffer16_subsequent),
        MAXWELL3D_REG_INDEX(index_buffer8_subsequent),
        MAXWELL3D_REG_INDEX(index_buffer32_first),
        MAXWELL3D_REG_INDEX(index_buffer16_first),
        MAXWELL3D_REG_INDEX(index_buffer8_first),
        MAXWELL3D_REG_INDEX(inline_index_2x16.even),
        MAXWELL3D_REG_INDEX(inline_index_4x8.index0),
        MAXWELL3D_REG_INDEX(vertex_array_instance_first),
        MAXWELL3D_REG_INDEX(vertex_array_instance_subsequent),
        MAXWELL3D_REG_INDEX(draw_texture.src_y0),
        MAXWELL3D_REG_INDEX(topology_override),
        MAXWELL3D_REG_INDEX(clear_surface),
    };
    return draws;
}

/// Executable and writing no guest memory (wait_for_idle is first: a host wait for MD, nothing for the MD-0 simulation).
const std::array<u32, 19>& Quiet() {
    static const std::array<u32, 19> quiet{
        MAXWELL3D_REG_INDEX(wait_for_idle),
        MAXWELL3D_REG_INDEX(shadow_ram_control),
        MAXWELL3D_REG_INDEX(load_mme.instruction_ptr),
        MAXWELL3D_REG_INDEX(load_mme.instruction),
        MAXWELL3D_REG_INDEX(load_mme.start_address),
        MAXWELL3D_REG_INDEX(falcon[4]),
        MAXWELL3D_REG_INDEX(bind_groups[0].raw_config),
        MAXWELL3D_REG_INDEX(bind_groups[1].raw_config),
        MAXWELL3D_REG_INDEX(bind_groups[2].raw_config),
        MAXWELL3D_REG_INDEX(bind_groups[3].raw_config),
        MAXWELL3D_REG_INDEX(bind_groups[4].raw_config),
        MAXWELL3D_REG_INDEX(render_enable.mode),
        MAXWELL3D_REG_INDEX(clear_report_value),
        MAXWELL3D_REG_INDEX(sync_info),
        MAXWELL3D_REG_INDEX(fragment_barrier),
        MAXWELL3D_REG_INDEX(invalidate_texture_data_cache),
        MAXWELL3D_REG_INDEX(tiled_cache_barrier),
        NativeRootTables::SelectorMethod,
        NativeRootTables::LoadMethod,
    };
    return quiet;
}

/// The mechanism over an identity address space: GPU address = device address.
struct IdentityEnv {
    std::uint64_t Generation() { return 1; }
    std::optional<std::uint64_t> DevicePage(std::uint64_t gpu) { return gpu; }
};

struct Verdict {
    VideoCommon::MacroReadMd::Decision decision;
    std::vector<u32> forward;
};

/// A mechanism with a snapshot of the page of `Page` at 100, `method` noted at 200 with `words` words of `values`, then
/// the decision for a read of `read_words` words at `address`.
Verdict MdAfter(const Regs& regs, u32 method, const std::vector<u32>& values, u64 address, u64 read_words,
                VideoCommon::MacroReadMd::Mechanism* use = nullptr) {
    namespace Md = VideoCommon::MacroReadMd;
    Md::Mechanism local(Md::Mode::Snapshot, false, 64, 16);
    Md::Mechanism& mech = use != nullptr ? *use : local;
    IdentityEnv env;
    std::vector<M::Segment> segments;
    std::uint64_t generation = 0;
    CHECK(mech.Translate(env, Page, 1, segments, generation));
    mech.Store(segments, 100, generation);
    FrontSimNote::NoteSentMethod(mech, env, regs.data(), method, values.data(), static_cast<u32>(values.size()), 200);
    CHECK(mech.Translate(env, address, read_words, segments, generation));
    Verdict verdict;
    verdict.forward.assign(read_words, 0);
    verdict.decision = mech.Decide(segments, generation, verdict.forward.data());
    return verdict;
}
} // namespace

TEST_CASE("Front sim note: a const buffer write is an upload at the address plus the offset before it moved",
          "[front-sim-note]") {
    // The registers are those after the entry: the offset moved by the entry's words.
    Regs regs = MakeRegs();
    for (u32 buffer = 0; buffer < 16; ++buffer) {
        INFO(buffer);
        regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] = 0x40 + 4;
        M::Simulation one;
        CHECK(ReadAfter(regs, Cb + buffer, 1, Page + 0x40, 1, one) == M::Reason::Forwardable);
        M::Simulation neighbour; // the word after and the word before are not written
        CHECK(ReadAfter(regs, Cb + buffer, 1, Page + 0x44, 1, neighbour) == M::Reason::Hit);
        M::Simulation before;
        CHECK(ReadAfter(regs, Cb + buffer, 1, Page + 0x3c, 1, before) == M::Reason::Hit);
    }
    // Six words in one entry: the offset after is 0x40 + 24.
    regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] = 0x40 + 24;
    M::Simulation six;
    CHECK(ReadAfter(regs, Cb + 3, 6, Page + 0x40, 6, six) == M::Reason::Forwardable);
    M::Simulation more; // one word past them is not covered
    CHECK(ReadAfter(regs, Cb + 3, 6, Page + 0x40, 7, more) == M::Reason::Written);
    const M::Totals t = six.Take();
    CHECK(t.uploads == 6);
}

TEST_CASE("Front sim note: report_semaphore.query is a report of 16 bytes at the report address", "[front-sim-note]") {
    const Regs regs = MakeRegs();
    constexpr u32 query = MAXWELL3D_REG_INDEX(report_semaphore.query);
    for (u32 word = 0; word < 4; ++word) {
        INFO(word);
        M::Simulation sim;
        CHECK(ReadAfter(regs, query, 1, Page + 0x800 + word * 4, 1, sim) == M::Reason::Written);
    }
    M::Simulation after;
    CHECK(ReadAfter(regs, query, 1, Page + 0x810, 1, after) == M::Reason::Hit);
    M::Simulation before;
    CHECK(ReadAfter(regs, query, 1, Page + 0x7fc, 1, before) == M::Reason::Hit);
    CHECK(after.Take().reports == 1);
}

TEST_CASE("Front sim note: launch_dma and inline_data are unranged writers", "[front-sim-note]") {
    const Regs regs = MakeRegs();
    for (const u32 method : {u32{MAXWELL3D_REG_INDEX(launch_dma)}, u32{MAXWELL3D_REG_INDEX(inline_data)}}) {
        INFO(method);
        M::Simulation sim;
        CHECK(ReadAfter(regs, method, 1, Page, 1, sim) == M::Reason::Unranged);
    }
}

TEST_CASE("Front sim note: every executable 3D method is a draw, a write of a known range or nothing", "[front-sim-note]") {
    const Regs regs = MakeRegs();
    for (const u32 method : Draws()) {
        INFO(method);
        M::Simulation sim;
        CHECK(ReadAfter(regs, method, 1, Page, 1, sim) == M::Reason::Hit);
        CHECK(sim.Take().hit_by[2] == 1); // a draw since the snapshot, no deferred call
    }
    for (const u32 method : Quiet()) {
        INFO(method);
        M::Simulation sim;
        CHECK(ReadAfter(regs, method, 1, Page, 1, sim) == M::Reason::Hit);
        CHECK(sim.Take().hit_by[0] == 1);
    }
}

TEST_CASE("Front sim note, MD: a const buffer write is an upload with its values at the address before the offset moved",
          "[front-sim-note]") {
    namespace Md = VideoCommon::MacroReadMd;
    Regs regs = MakeRegs();
    for (u32 buffer = 0; buffer < 16; ++buffer) {
        INFO(buffer);
        regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] = 0x40 + 4;
        const Verdict one = MdAfter(regs, Cb + buffer, {0x1234}, Page + 0x40, 1);
        CHECK(one.decision.action == Md::Action::Forward);
        CHECK(one.forward[0] == 0x1234);
        CHECK(MdAfter(regs, Cb + buffer, {0x1234}, Page + 0x44, 1).decision.action == Md::Action::Hit);
        CHECK(MdAfter(regs, Cb + buffer, {0x1234}, Page + 0x3c, 1).decision.action == Md::Action::Hit);
    }
    regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] = 0x40 + 24;
    const Verdict six = MdAfter(regs, Cb + 3, {1, 2, 3, 4, 5, 6}, Page + 0x40, 6);
    CHECK(six.decision.action == Md::Action::Forward);
    CHECK(six.forward == std::vector<u32>{1, 2, 3, 4, 5, 6});
    const Verdict inner = MdAfter(regs, Cb + 3, {1, 2, 3, 4, 5, 6}, Page + 0x48, 2);
    CHECK(inner.forward == std::vector<u32>{3, 4});
    CHECK(MdAfter(regs, Cb + 3, {1, 2, 3, 4, 5, 6}, Page + 0x40, 7).decision.reason == M::Reason::Written);
}

TEST_CASE("Front sim note, MD: report_semaphore.query writes 16 bytes at the report address, nothing to forward",
          "[front-sim-note]") {
    namespace Md = VideoCommon::MacroReadMd;
    const Regs regs = MakeRegs();
    constexpr u32 query = MAXWELL3D_REG_INDEX(report_semaphore.query);
    for (u32 word = 0; word < 4; ++word) {
        INFO(word);
        const Verdict verdict = MdAfter(regs, query, {1}, Page + 0x800 + word * 4, 1);
        CHECK(verdict.decision.action == Md::Action::Miss);
        CHECK(verdict.decision.reason == M::Reason::Written);
    }
    CHECK(MdAfter(regs, query, {1}, Page + 0x810, 1).decision.action == Md::Action::Hit);
    CHECK(MdAfter(regs, query, {1}, Page + 0x7fc, 1).decision.action == Md::Action::Hit);
}

TEST_CASE("Front sim note, MD: launch_dma, inline_data and wait_for_idle drop the snapshots, draws and the rest do not",
          "[front-sim-note]") {
    namespace Md = VideoCommon::MacroReadMd;
    const Regs regs = MakeRegs();
    for (const u32 method : {u32{MAXWELL3D_REG_INDEX(launch_dma)}, u32{MAXWELL3D_REG_INDEX(inline_data)},
                             u32{MAXWELL3D_REG_INDEX(wait_for_idle)}}) {
        INFO(method);
        const Verdict verdict = MdAfter(regs, method, {1}, Page, 1);
        CHECK(verdict.decision.action == Md::Action::Miss);
        CHECK(verdict.decision.reason == M::Reason::Unranged);
    }
    for (const u32 method : Draws()) {
        INFO(method);
        CHECK(MdAfter(regs, method, {1}, Page, 1).decision.action == Md::Action::Hit);
    }
    for (const u32 method : Quiet()) {
        if (method == MAXWELL3D_REG_INDEX(wait_for_idle)) {
            continue;
        }
        INFO(method);
        CHECK(MdAfter(regs, method, {1}, Page, 1).decision.action == Md::Action::Hit);
    }
}

TEST_CASE("Front sim note, MD: the registers decide the address, and an address that does not translate is unranged",
          "[front-sim-note]") {
    namespace Md = VideoCommon::MacroReadMd;
    struct HoleEnv : IdentityEnv {
        std::optional<std::uint64_t> DevicePage(std::uint64_t gpu) {
            return gpu >= Page + 0x1000 ? std::nullopt : std::optional<std::uint64_t>{gpu};
        }
    };
    Regs regs = MakeRegs();
    // The buffer sits in a page that is not mapped: the words cannot be followed.
    regs[MAXWELL3D_REG_INDEX(const_buffer.address_low)] = static_cast<u32>(Page) + 0x1000;
    regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] = 4;
    Md::Mechanism mech(Md::Mode::Snapshot, false, 64, 16);
    IdentityEnv ok;
    std::vector<M::Segment> segments;
    std::uint64_t generation = 0;
    CHECK(mech.Translate(ok, Page, 1, segments, generation));
    mech.Store(segments, 100, generation);
    HoleEnv hole;
    FrontSimNote::NoteSentMethod(mech, hole, regs.data(), Cb, std::vector<u32>{1}.data(), 1, 200);
    CHECK(mech.Translate(ok, Page, 1, segments, generation));
    CHECK(mech.Decide(segments, generation, nullptr).reason == M::Reason::Unranged);
}
} // namespace Tegra::Engines
