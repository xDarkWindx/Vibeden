// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// B4 step 8 (docs/native-shader-gaps.md S15.44): video_core/mesh_stats.h, the [Mesh] line. tools/mesh-state-harness
// builds this file alone.

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "video_core/mesh_stats.h"

using namespace VideoCommon;

TEST_CASE("The mesh line counts pipelines, draws and refusals by reason, then starts over", "[mesh-state][mesh-stats]") {
    MeshStats::Counters counters;
    MeshStats::NotePipeline(counters, true, MeshDraw::PipelineRefusal::None, 0);
    MeshStats::NotePipeline(counters, false, MeshDraw::PipelineRefusal::None, 2);
    MeshStats::NotePipeline(counters, false, MeshDraw::PipelineRefusal::None, 0);
    MeshStats::NotePipeline(counters, false, MeshDraw::PipelineRefusal::OutputVertices, 1);
    for (int draw = 0; draw < 8; ++draw) {
        MeshStats::NoteDraw(counters, {.groups = 10, .first_nonzero = draw == 0, .quad_topology = draw == 7},
                            draw < 2);
    }
    MeshStats::NoteDrawRefusal(counters, MeshDraw::DrawRefusal::Indirect);
    MeshStats::Add(counters.header_refreshes);
    const std::string line{MeshStats::Report(counters, 2.0)};
    INFO(line);
    REQUIRE(line == "[Mesh] pipelines: task 1, mesh 2, refused mesh vertices above maxMeshOutputVertices 1; "
                    "constant stage buffer addresses clamped at translation 3; draws 4/s, groups 40/s, first vertex "
                    "not zero (ignored, not demonstrated) 1, instanced (drawn once) 2, quad topology (groups as counted) 1, "
                    "refused indirect mesh draw 1; "
                    "primitive header changed in memory 1");
    // A game without task or mesh programs reports zeros (the controls of the round).
    REQUIRE(MeshStats::Report(counters, 2.0) ==
            "[Mesh] pipelines: task 0, mesh 0, refused 0; constant stage buffer addresses clamped at translation 0; "
            "draws 0/s, groups 0/s, first vertex not zero (ignored, not demonstrated) 0, instanced (drawn once) 0, "
            "quad topology (groups as counted) 0, refused 0; primitive header changed in memory 0");
}
