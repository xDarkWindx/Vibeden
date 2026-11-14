// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// R4 (docs/architecture-plan.md 12.6): the one list of what the shader translation gives up
// (shader_recompiler/degradation.h): names, severities, the mirrored fields and the text of the line the pipeline caches
// write. Cloud run, with the backend objects of tools/native-mesh-harness/run.sh (NATIVE_MESH_BUILD_ONLY=1):
//   NATIVE_IR_TEST=shader_degradations.cpp NATIVE_IR_BACKEND_OBJ=<mesh out>/obj sh tools/native-shader-harness/ir_suite.sh '[degradations]'

#include <functional>
#include <set>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "shader_recompiler/backend/bindings.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/degradation.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/object_pool.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/runtime_info.h"
#include "shader_recompiler/shader_info.h"
#include "native_shader_environment.h"

namespace {
using Shader::Degradation;

u32 Count(const Shader::Info& info, Degradation id) {
    return Shader::DegradationCount(info, id);
}
} // Anonymous namespace

TEST_CASE("Every degradation has a name of its own, a severity and a description", "[degradations]") {
    std::set<std::string_view> names;
    size_t index{};
    for (const auto& entry : Shader::DEGRADATIONS) {
        INFO("entry " << index << " " << entry.name);
        REQUIRE(static_cast<size_t>(entry.id) == index++);
        REQUIRE(!entry.name.empty());
        REQUIRE(!entry.description.empty());
        REQUIRE(names.insert(entry.name).second);
        REQUIRE(Shader::SeverityName(entry.severity) != "unknown");
        REQUIRE(&Shader::EntryOf(entry.id) == &entry);
    }
    REQUIRE(names.size() == Shader::NUM_DEGRADATIONS);
}

TEST_CASE("Mirrored entries read their Info field and the others the counters", "[degradations]") {
    // The six fields that existed before the list keep their own writers and readers; DegradationCount reads them,
    // and a Record of a mirrored entry would be lost (never done). Every other entry reads its counter.
    for (const auto& entry : Shader::DEGRADATIONS) {
        INFO(entry.name);
        Shader::Info info;
        info.degradations.Record(entry.id, 7);
        REQUIRE(Count(info, entry.id) == (entry.mirrored ? 0U : 7U));
    }
    Shader::Info info;
    info.untracked_global_accesses = 1;
    info.untracked_global_no_low_address = 2;
    info.storage_candidates_dropped = 3;
    info.undeclared_dynamic_pointer_leaves = 4;
    info.undefined_u32_values = 5;
    info.undefined_u1_values = 6;
    REQUIRE(Count(info, Degradation::UntrackedGlobalAccess) == 1);
    REQUIRE(Count(info, Degradation::UntrackedGlobalNoLowAddress) == 2);
    REQUIRE(Count(info, Degradation::StorageCandidateDropped) == 3);
    REQUIRE(Count(info, Degradation::UndeclaredDynamicPointerLeaf) == 4);
    REQUIRE(Count(info, Degradation::UndefinedU32) == 5);
    REQUIRE(Count(info, Degradation::UndefinedU1) == 6);
    size_t mirrored{};
    for (const auto& entry : Shader::DEGRADATIONS) {
        mirrored += entry.mirrored ? 1 : 0;
    }
    REQUIRE(mirrored == 6);
}

TEST_CASE("The line of a program lists its entries and its worst severity, undefined values for native only",
          "[degradations]") {
    Shader::Info info;
    REQUIRE_FALSE(Shader::WorstDegradation(info, true).has_value());
    REQUIRE(Shader::DegradationList(info, true).empty());
    info.undefined_u32_values = 3;
    REQUIRE(Shader::WorstDegradation(info, true) == Shader::DegradationSeverity::Informational);
    REQUIRE_FALSE(Shader::WorstDegradation(info, false).has_value());
    REQUIRE(Shader::DegradationList(info, true) == " undefined_u32=3");
    REQUIRE(Shader::DegradationList(info, false).empty());
    info.degradations.Record(Degradation::Fp32DenormFlushAndPreserve);
    REQUIRE(Shader::WorstDegradation(info, true) == Shader::DegradationSeverity::Precision);
    info.degradations.Record(Degradation::BarrierWithoutDeviceMemory, 2);
    info.untracked_global_accesses = 4;
    REQUIRE(Shader::WorstDegradation(info, false) == Shader::DegradationSeverity::Image);
    REQUIRE(Shader::DegradationList(info, true) ==
            " untracked_global_access=4 undefined_u32=3 fp32_denorm_flush_and_preserve=1 barrier_without_device_memory=2");
}

TEST_CASE("The VertexB degradations join the merged program's", "[degradations]") {
    Shader::Degradations a, b;
    a.Record(Degradation::LoopSafetyGuard);
    b.Record(Degradation::LoopSafetyGuard, 2);
    b.Record(Degradation::DemoteAsKill);
    a.Join(b);
    REQUIRE(a.Count(Degradation::LoopSafetyGuard) == 3);
    REQUIRE(a.Count(Degradation::DemoteAsKill) == 1);
}
