// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 34 (GPU-AFFINITY): video_core/gpu_thread_placement.h, the masks of gpu_thread_placement=pin.
// Run by tools/policy-harness (-O2, ASan+UBSan) and its mutants.py.

#include <cstdint>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "video_core/gpu_thread_placement.h"

namespace {
namespace G = VideoCommon::GpuThreadPlacement;

// Windows numbers logical processors so that SMT siblings are adjacent.
struct Builder {
    G::Topology topology;
    std::uint32_t next = 0;

    std::uint64_t AddCores(std::uint32_t cores, std::uint32_t threads_per_core, std::uint8_t efficiency_class) {
        std::uint64_t added = 0;
        for (std::uint32_t core = 0; core < cores; ++core) {
            const std::uint64_t mask = ((std::uint64_t{1} << threads_per_core) - 1) << next;
            topology.cores.push_back({mask, efficiency_class});
            next += threads_per_core;
            added |= mask;
        }
        topology.logical_processors = next;
        return added;
    }
};

G::Topology Uniform(std::uint32_t cores, std::uint32_t threads_per_core) {
    Builder builder;
    builder.AddCores(cores, threads_per_core, 0);
    return builder.topology;
}

void CheckNotPlaced(const G::Plan& plan) {
    CHECK_FALSE(plan.Enabled());
    for (const G::Role role : {G::Role::Front, G::Role::Back, G::Role::Render, G::Role::Guest}) {
        CHECK(G::MaskFor(plan, role) == 0);
    }
}

} // namespace

TEST_CASE("policy gpu_thread_placement plan: Ryzen 7 5700X, the render thread's core only when it exists",
          "[policy-pure][gpu-placement]") {
    const G::Topology cpu = Uniform(8, 2); // 8 cores, 16 logical processors
    const G::Plan two = G::MakePlan(cpu, false);
    CHECK(two.front == 0x000C);
    CHECK(two.back == 0x0030);
    CHECK(two.render == 0);
    CHECK(two.guest == 0xFFC3); // 6 whole cores for the 6 guest cores
    CHECK(two.performance_cores == 8);
    CHECK(two.reserved == 2);
    const G::Plan three = G::MakePlan(cpu, true);
    CHECK(three.front == 0x000C);
    CHECK(three.back == 0x0030);
    CHECK(three.render == 0x00C0);
    CHECK(three.guest == 0xFF03); // 5 cores, 10 logical processors
    CHECK(G::MaskFor(three, G::Role::Front) == three.front);
    CHECK(G::MaskFor(three, G::Role::Back) == three.back);
    CHECK(G::MaskFor(three, G::Role::Render) == three.render);
    CHECK(G::MaskFor(three, G::Role::Guest) == three.guest);
    // No logical processor is in two masks, and every one is in some mask.
    CHECK((three.front & three.back) == 0);
    CHECK(((three.front | three.back | three.render) & three.guest) == 0);
    CHECK((three.front | three.back | three.render | three.guest) == 0xFFFF);
}

TEST_CASE("policy gpu_thread_placement plan: the core of logical processor 0 never takes a GPU thread",
          "[policy-pure][gpu-placement]") {
    // Hybrid with the efficiency cores first: logical processor 0 is an efficiency core, the first performance cores
    // take the GPU threads.
    Builder builder;
    const std::uint64_t e = builder.AddCores(4, 1, 0);
    const std::uint64_t p = builder.AddCores(6, 2, 1);
    const G::Plan plan = G::MakePlan(builder.topology, false);
    CHECK(plan.front == 0x0030);
    CHECK(plan.back == 0x00C0);
    CHECK(plan.guest == ((p | e) & ~0xF0ULL)); // the guests keep every other core of group 0
    CHECK(plan.performance_cores == 6);
    CHECK(plan.efficiency_cores == 4);
    // A performance core 0 is skipped too.
    Builder hybrid;
    const std::uint64_t p0 = hybrid.AddCores(8, 2, 1);
    hybrid.AddCores(8, 1, 0);
    const G::Plan i9 = G::MakePlan(hybrid.topology, true);
    CHECK(i9.front == 0x000C);
    CHECK(i9.back == 0x0030);
    CHECK(i9.render == 0x00C0);
    CHECK((i9.guest & p0) == 0xFF03);
}

TEST_CASE("policy gpu_thread_placement plan: too few cores places nothing",
          "[policy-pure][gpu-placement]") {
    CheckNotPlaced(G::MakePlan(G::Topology{}, false));
    // Two GPU threads and two guest cores: four cores place, three do not.
    CHECK(G::MakePlan(Uniform(4, 2), false).Enabled());
    CheckNotPlaced(G::MakePlan(Uniform(3, 2), false));
    // With the render thread: five cores place, four do not.
    CHECK(G::MakePlan(Uniform(5, 1), true).Enabled());
    CheckNotPlaced(G::MakePlan(Uniform(4, 2), true));
    // Efficiency cores do not count toward the threshold.
    Builder builder;
    builder.AddCores(3, 2, 1);
    builder.AddCores(8, 1, 0);
    CheckNotPlaced(G::MakePlan(builder.topology, false));
}

TEST_CASE("policy gpu_thread_placement plan: the log line says the masks or why nothing is placed",
          "[policy-pure][gpu-placement]") {
    const G::Topology cpu = Uniform(8, 2);
    CHECK(G::Describe(G::MakePlan(cpu, false), cpu) ==
          "GPU front 0xc, GPU back 0x30, guest cores 0xffc3 (8 performance and 0 efficiency cores)");
    CHECK(G::Describe(G::MakePlan(cpu, true), cpu) ==
          "GPU front 0xc, GPU back 0x30, GPU render 0xc0, guest cores 0xff03 (8 performance and 0 efficiency cores)");
    const G::Topology small = Uniform(4, 2);
    CHECK(G::Describe(G::MakePlan(small, true), small) ==
          "not placed (4 performance and 0 efficiency cores): needs 5 performance cores, one each for the 3 GPU "
          "threads (not the core of logical processor 0) and 2 for the guest cores");
    G::Topology groups = Uniform(8, 2);
    groups.logical_processors = 24; // 8 more outside processor group 0
    CHECK(G::Describe(G::MakePlan(groups, false), groups) ==
          "GPU front 0xc, GPU back 0x30, guest cores 0xffc3 (8 performance and 0 efficiency cores, 8 of 24 logical "
          "processors outside group 0 not placed)");
}
