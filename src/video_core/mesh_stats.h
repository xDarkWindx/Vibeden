// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <sstream>
#include <string>

#include "video_core/mesh_draw.h"

// The [Mesh] line (B4 step 8, docs/native-shader-gaps.md S15.44 and S15.48): task and mesh pipelines and draws per
// report of the back thread statistics. Everything here is counted only while the statistics are on
// (BackStats::Enabled() at each call site); with them off the mesh path costs what steps 6 and 7 cost, nothing more.
// Pipelines are built on worker threads and draws are recorded on the GPU thread, so the counters are atomics.
// Pure on purpose (integers and text): tools/mesh-state-harness builds it with its cases.
namespace VideoCommon::MeshStats {

struct Counters {
    std::atomic<std::uint64_t> task_pipelines{};
    std::atomic<std::uint64_t> mesh_pipelines{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(MeshDraw::PipelineRefusal::Count)>
        pipeline_refusals{};
    std::atomic<std::uint64_t> constant_clamps{}; ///< S15-D20, at translation: not that the access ran
    std::atomic<std::uint64_t> draws{};
    std::atomic<std::uint64_t> groups{};
    std::atomic<std::uint64_t> draws_first_nonzero{}; ///< P5/S15-D21: the first vertex is ignored, not demonstrated
    std::atomic<std::uint64_t> draws_instanced{};     ///< more than one instance: drawn once, as the reference
    std::atomic<std::uint64_t> draws_quad_topology{}; ///< Smell-D7: quads in the topology register, groups unchanged
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(MeshDraw::DrawRefusal::Count)> draw_refusals{};
    std::atomic<std::uint64_t> header_refreshes{}; ///< S15-D16: the primitive header changed in memory
};

[[nodiscard]] inline Counters& Get() {
    static Counters counters;
    return counters;
}

inline void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value = 1) {
    counter.fetch_add(value, std::memory_order_relaxed);
}

/// A task or mesh program whose pipeline was checked against the device (accepted or refused).
inline void NotePipeline(Counters& counters, bool task, MeshDraw::PipelineRefusal refusal,
                         std::uint32_t constant_clamps) {
    if (refusal == MeshDraw::PipelineRefusal::None) {
        Add(task ? counters.task_pipelines : counters.mesh_pipelines);
    } else {
        Add(counters.pipeline_refusals[static_cast<std::size_t>(refusal)]);
    }
    Add(counters.constant_clamps, constant_clamps);
}

/// A mesh draw that was recorded.
inline void NoteDraw(Counters& counters, const MeshDraw::Launch& launch, bool instanced) {
    Add(counters.draws);
    Add(counters.groups, launch.groups);
    if (launch.first_nonzero) {
        Add(counters.draws_first_nonzero);
    }
    if (instanced) {
        Add(counters.draws_instanced);
    }
    if (launch.quad_topology) {
        Add(counters.draws_quad_topology);
    }
}

inline void NoteDrawRefusal(Counters& counters, MeshDraw::DrawRefusal refusal) {
    Add(counters.draw_refusals[static_cast<std::size_t>(refusal)]);
}

/// The [Mesh] line of one report: takes the counters (and resets them) over `seconds`. `refusals`, when given, receives the
/// pipelines and draws refused among the counters taken: the alarm of the line (docs/back-thread-split-plan.md 3.29),
/// from the same values the text prints.
[[nodiscard]] inline std::string Report(Counters& counters, double seconds, std::uint64_t* refusals = nullptr) {
    const auto take = [](std::atomic<std::uint64_t>& counter) {
        return counter.exchange(0, std::memory_order_relaxed);
    };
    const auto rate = [&](std::uint64_t value) {
        return seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0;
    };
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.setf(std::ios::fixed);
    out.precision(0);
    out << "[Mesh] pipelines: task " << take(counters.task_pipelines) << ", mesh " << take(counters.mesh_pipelines);
    out << ", refused";
    bool any{};
    for (std::size_t index = 1; index < counters.pipeline_refusals.size(); ++index) {
        if (const std::uint64_t value{take(counters.pipeline_refusals[index])}; value != 0) {
            out << (any ? "; " : " ") << MeshDraw::Name(static_cast<MeshDraw::PipelineRefusal>(index)) << " " << value;
            any = true;
            if (refusals != nullptr) {
                *refusals += value;
            }
        }
    }
    out << (any ? "" : " 0") << "; constant stage buffer addresses clamped at translation "
        << take(counters.constant_clamps);
    out << "; draws " << rate(take(counters.draws)) << "/s, groups " << rate(take(counters.groups)) << "/s";
    out << ", first vertex not zero (ignored, not demonstrated) " << take(counters.draws_first_nonzero);
    out << ", instanced (drawn once) " << take(counters.draws_instanced);
    out << ", quad topology (groups as counted) " << take(counters.draws_quad_topology);
    out << ", refused";
    any = false;
    for (std::size_t index = 1; index < counters.draw_refusals.size(); ++index) {
        if (const std::uint64_t value{take(counters.draw_refusals[index])}; value != 0) {
            out << (any ? "; " : " ") << MeshDraw::Name(static_cast<MeshDraw::DrawRefusal>(index)) << " " << value;
            any = true;
            if (refusals != nullptr) {
                *refusals += value;
            }
        }
    }
    out << (any ? "" : " 0") << "; primitive header changed in memory " << take(counters.header_refreshes);
    return out.str();
}

} // namespace VideoCommon::MeshStats
