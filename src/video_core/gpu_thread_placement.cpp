// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 34 (GPU-AFFINITY): gpu_thread_placement=pin applied to the calling thread. The plan is pure
// (gpu_thread_placement.h); here the topology is read (Windows: GetLogicalProcessorInformationEx, as xDarkWindx/xFritchx
// e9a04cc5 ReadPinningTopology does, cores only) and the mask set with SetThreadGroupAffinity on processor group 0.

#include "video_core/gpu_thread_placement.h"

#include <cstdlib>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "common/error.h"
#include "common/logging.h"
#include "core/policy_registry.h"

namespace VideoCommon::GpuThreadPlacement {

namespace {

#ifdef _WIN32
Topology ReadTopology() {
    Topology topology;
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
    std::vector<std::uint8_t> buffer(length);
    if (length == 0 ||
        !GetLogicalProcessorInformationEx(
            RelationProcessorCore, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data()), &length)) {
        LOG_WARNING(HW_GPU, "[Policy] gpu_thread_placement: the processor topology could not be read: {}",
                    Common::GetLastErrorMsg());
        return topology;
    }
    for (DWORD offset = 0; offset < length;) {
        const auto* entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);
        if (entry->Size == 0) {
            break;
        }
        if (entry->Relationship == RelationProcessorCore) {
            const PROCESSOR_RELATIONSHIP& core = entry->Processor;
            for (WORD i = 0; i < core.GroupCount; ++i) {
                topology.logical_processors +=
                    static_cast<std::uint32_t>(std::popcount(static_cast<std::uint64_t>(core.GroupMask[i].Mask)));
            }
            if (core.GroupCount > 0 && core.GroupMask[0].Group == 0) {
#ifdef _MSC_VER
                const std::uint8_t efficiency_class = core.EfficiencyClass;
#else
                const std::uint8_t efficiency_class = core.Reserved[0]; // EfficiencyClass in older MinGW headers
#endif
                topology.cores.push_back({static_cast<std::uint64_t>(core.GroupMask[0].Mask), efficiency_class});
            }
        }
        offset += entry->Size;
    }
    return topology;
}

// Experiment EDEN_GPU_CPU_SETS=1 (docs/env-switches.md; off by default): pin keeps only the guest cores off the GPU
// threads' cores, so VulkanWorker, HostTiming, the fence thread, shader workers and the driver's threads may still run on
// their SMT siblings. With the key the process default CPU sets leave those cores out, and each GPU thread selects its
// own core's sets (an explicit selection overrides the default). To be removed or promoted after the A/B.
bool CpuSetsExperiment() {
    static const bool on = [] {
        const char* const value = std::getenv("EDEN_GPU_CPU_SETS");
        return value != nullptr && value[0] == '1';
    }();
    return on;
}

#ifdef _MSC_VER
/// The CPU set ids of group 0's logical processors inside `mask` (`inside`), or of every other one (`!inside`).
std::vector<ULONG> CpuSetIds(std::uint64_t mask, bool inside) {
    std::vector<ULONG> ids;
    ULONG length = 0;
    GetSystemCpuSetInformation(nullptr, 0, &length, GetCurrentProcess(), 0);
    std::vector<std::uint8_t> buffer(length);
    if (length == 0 || !GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data()), length,
                                                   &length, GetCurrentProcess(), 0)) {
        return ids;
    }
    for (ULONG offset = 0; offset < length;) {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
        if (info->Size == 0) {
            break;
        }
        if (info->Type == CpuSetInformation) {
            const auto index = info->CpuSet.LogicalProcessorIndex;
            const bool in_mask = info->CpuSet.Group == 0 && index < 64 && ((mask >> index) & 1) != 0;
            if (in_mask == inside) {
                ids.push_back(info->CpuSet.Id);
            }
        }
        offset += info->Size;
    }
    return ids;
}
bool SetProcessCpuSets(const std::vector<ULONG>& ids) {
    return SetProcessDefaultCpuSets(GetCurrentProcess(), ids.data(), static_cast<ULONG>(ids.size())) != FALSE;
}
bool SetThreadCpuSets(const std::vector<ULONG>& ids) {
    return SetThreadSelectedCpuSets(GetCurrentThread(), ids.data(), static_cast<ULONG>(ids.size())) != FALSE;
}
#else
// Older MinGW headers declare neither the CPU set calls nor their structure: no ids, and the callers log that nothing
// was set.
std::vector<ULONG> CpuSetIds(std::uint64_t, bool) {
    return {};
}
bool SetProcessCpuSets(const std::vector<ULONG>&) {
    return false;
}
bool SetThreadCpuSets(const std::vector<ULONG>&) {
    return false;
}
#endif

void ApplyProcessCpuSets(const Plan& plan) {
    if (!plan.Enabled()) {
        LOG_WARNING(HW_GPU, "[Experiment] EDEN_GPU_CPU_SETS=1: nothing done: the GPU threads are not placed");
        return;
    }
    const std::vector<ULONG> ids = CpuSetIds(plan.front | plan.back | plan.render, false);
    if (ids.empty() || !SetProcessCpuSets(ids)) {
        LOG_WARNING(HW_GPU, "[Experiment] EDEN_GPU_CPU_SETS=1: process default CPU sets not set ({} sets): {}",
                    ids.size(), Common::GetLastErrorMsg());
        return;
    }
    LOG_INFO(HW_GPU, "[Experiment] EDEN_GPU_CPU_SETS=1: the process default CPU sets leave the GPU threads' cores out "
                     "({} sets kept)", ids.size());
}
#endif

/// Made and logged once, at the first placed thread; nothing is placed on another OS (said once).
const Plan& SessionPlan() {
    static const Plan plan = [] {
#ifdef _WIN32
        // The render thread exists with render_thread lent, verify or on (the Vulkan rasterizer starts it).
        const bool render_core = ::Core::Policy::Session().render_thread != ::Core::Policy::RenderThread::Off;
        const Topology topology = ReadTopology();
        const Plan made = MakePlan(topology, render_core);
        LOG_INFO(HW_GPU, "[Policy] gpu_thread_placement=pin: {}", Describe(made, topology));
        if (CpuSetsExperiment()) {
            ApplyProcessCpuSets(made);
        }
        return made;
#else
        LOG_WARNING(HW_GPU, "[Policy] gpu_thread_placement=pin: not placed: only Windows applies it");
        return Plan{};
#endif
    }();
    return plan;
}

} // namespace

void PinCurrentThread(Role role) {
    if (!::Core::Policy::Session().gpu_thread_placement_pin) {
#ifdef _WIN32
        static const bool said = [] {
            if (CpuSetsExperiment()) {
                LOG_WARNING(HW_GPU, "[Experiment] EDEN_GPU_CPU_SETS=1: nothing done: gpu_thread_placement is off");
            }
            return true;
        }();
        (void)said;
#endif
        return;
    }
    const std::uint64_t mask = MaskFor(SessionPlan(), role);
    if (mask == 0) {
        return; // the plan's line said why
    }
#ifdef _WIN32
    GROUP_AFFINITY affinity{};
    affinity.Mask = static_cast<KAFFINITY>(mask);
    affinity.Group = 0;
    if (!SetThreadGroupAffinity(GetCurrentThread(), &affinity, nullptr)) {
        LOG_WARNING(HW_GPU, "[Policy] gpu_thread_placement=pin: {} not placed on {:#x}: {}", RoleName(role), mask,
                    Common::GetLastErrorMsg());
        return;
    }
    LOG_INFO(HW_GPU, "[Policy] gpu_thread_placement=pin: {} placed on {:#x}", RoleName(role), mask);
    if (role != Role::Guest && CpuSetsExperiment()) {
        const std::vector<ULONG> ids = CpuSetIds(mask, true);
        if (ids.empty() || !SetThreadCpuSets(ids)) {
            LOG_WARNING(HW_GPU, "[Experiment] EDEN_GPU_CPU_SETS=1: {} CPU sets not selected ({} sets): {}",
                        RoleName(role), ids.size(), Common::GetLastErrorMsg());
        }
    }
#endif
}

} // namespace VideoCommon::GpuThreadPlacement
