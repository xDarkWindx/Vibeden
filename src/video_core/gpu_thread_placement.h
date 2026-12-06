// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/draw-path-plan.md 34 (GPU-AFFINITY, policy gpu_thread_placement=off|pin): where the GPU threads and the guest
// cores run. Pure: the plan is a function of the CPU topology the host reports (processor group 0) and of whether the
// render thread exists; gpu_thread_placement.cpp reads the topology, applies the masks on Windows and logs the plan.
// Adapted from xDarkWindx/xFritchx bcb57076 and e9a04cc5 (ThreadPinning::MakePlan): the front and the back each get a whole
// physical core, the guest cores keep off them, so no SMT sibling shares a GPU thread's core. Here the render thread
// (render_thread lent, verify or on) gets a third core; the guest cores take every other core of group 0 (the reference
// leaves efficiency cores out of the guests' mask); L3 grouping (X3D, several CCDs) is not ported.

#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace VideoCommon::GpuThreadPlacement {

enum class Role : std::uint8_t { Front, Back, Render, Guest, Background, Worker };

/// A physical core of processor group 0: its logical processors (SMT siblings) and its efficiency class (higher is
/// faster; equal on every core of a CPU that is not hybrid).
struct Core {
    std::uint64_t mask;
    std::uint8_t efficiency_class;
};

struct Topology {
    std::vector<Core> cores; ///< in the host's enumeration order
    std::uint32_t logical_processors{}; ///< in every processor group; only group 0 is placed
};

/// Each GPU thread's core needs this many physical cores left to the guest cores, or nothing is placed.
inline constexpr std::size_t MinGuestCores = 2;

struct Plan {
    std::uint64_t front{};
    std::uint64_t back{};
    std::uint64_t render{};
    std::uint64_t worker{};
    std::uint64_t guest{};
    std::size_t performance_cores{};
    std::size_t efficiency_cores{};
    std::size_t reserved{}; ///< cores the GPU threads need (2, or 3 with the render thread)

    /// All masks are zero when nothing is placed.
    [[nodiscard]] bool Enabled() const {
        return front != 0;
    }
};

/// The front, the back and (with `render_core`) the render thread each take one core of the fastest efficiency class,
/// in enumeration order, skipping the core of logical processor 0 (it takes most interrupts); the guest cores take every
/// other core of group 0. Nothing is placed when the fastest class cannot give the GPU threads their cores and still
/// leave MinGuestCores of its cores to the guests.
[[nodiscard]] inline Plan MakePlan(const Topology& topology, bool render_core) {
    Plan plan;
    plan.reserved = render_core ? 3 : 2;
    if (topology.cores.empty()) {
        return plan;
    }
    std::uint8_t fastest = 0;
    for (const Core& core : topology.cores) {
        fastest = core.efficiency_class > fastest ? core.efficiency_class : fastest;
    }
    std::uint64_t all = 0;
    std::vector<std::uint64_t> gpu;
    for (const Core& core : topology.cores) {
        all |= core.mask;
        if (core.efficiency_class != fastest) {
            ++plan.efficiency_cores;
            continue;
        }
        ++plan.performance_cores;
        if ((core.mask & 1) == 0 && gpu.size() < plan.reserved) {
            gpu.push_back(core.mask);
        }
    }
    if (gpu.size() < plan.reserved || plan.performance_cores < plan.reserved + MinGuestCores) {
        return plan;
    }
    plan.front = gpu[0];
    plan.back = gpu[1];
    plan.render = render_core ? gpu[2] : 0;
    plan.guest = all & ~(plan.front | plan.back | plan.render);
    plan.worker = plan.guest;
    return plan;
}

/// The mask of `role` (0: leave the thread where the system puts it).
[[nodiscard]] constexpr std::uint64_t MaskFor(const Plan& plan, Role role) {
    switch (role) {
    case Role::Front:
        return plan.front;
    case Role::Back:
        return plan.back;
    case Role::Render:
        return plan.render;
    case Role::Worker:
        return plan.worker;
    case Role::Guest:
    case Role::Background:
        return plan.guest;
    }
    return 0;
}

/// The log line's text: the masks, or why nothing is placed, and what the host reported.
[[nodiscard]] inline std::string Describe(const Plan& plan, const Topology& topology) {
    const auto hex = [](std::uint64_t value) {
        static constexpr char digits[] = "0123456789abcdef";
        std::string text;
        do {
            text.insert(text.begin(), digits[value & 15]);
            value >>= 4;
        } while (value != 0);
        return "0x" + text;
    };
    std::string cpu = std::to_string(plan.performance_cores) + " performance and " +
                      std::to_string(plan.efficiency_cores) + " efficiency cores";
    std::uint32_t group0 = 0;
    for (const Core& core : topology.cores) {
        group0 += static_cast<std::uint32_t>(std::popcount(core.mask));
    }
    if (topology.logical_processors > group0) {
        cpu += ", " + std::to_string(topology.logical_processors - group0) + " of " +
               std::to_string(topology.logical_processors) + " logical processors outside group 0 not placed";
    }
    if (!plan.Enabled()) {
        return "not placed (" + cpu + "): needs " + std::to_string(plan.reserved + MinGuestCores) +
               " performance cores, one each for the " + std::to_string(plan.reserved) +
               " GPU threads (not the core of logical processor 0) and " + std::to_string(MinGuestCores) +
               " for the guest cores";
    }
    std::string text = "GPU front " + hex(plan.front) + ", GPU back " + hex(plan.back);
    if (plan.render != 0) {
        text += ", GPU render " + hex(plan.render);
    }
    return text + ", guest cores " + hex(plan.guest) + " (" + cpu + ")";
}

[[nodiscard]] constexpr const char* RoleName(Role role) {
    switch (role) {
    case Role::Front:
        return "GPU front";
    case Role::Back:
        return "GPU back";
    case Role::Render:
        return "GPU render";
    case Role::Guest:
        return "guest core";
    case Role::Background:
        return "GPU helper";
    case Role::Worker:
        return "Vulkan worker";
    }
    return "?";
}

/// gpu_thread_placement.cpp, the first statements of each placed thread: with gpu_thread_placement=pin, moves the calling
/// thread to its role's mask (the plan is made and logged once, at the first call); logs the move or its failure. With
/// off, nothing. Not pure: it reads the session's policies and, on Windows, the host's topology.
void PinCurrentThread(Role role);

} // namespace VideoCommon::GpuThreadPlacement
