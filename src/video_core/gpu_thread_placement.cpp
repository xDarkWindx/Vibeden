// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 34 (GPU-AFFINITY): gpu_thread_placement=pin applied to the calling thread. The plan is pure
// (gpu_thread_placement.h); here the topology is read (Windows: GetLogicalProcessorInformationEx, as xDarkWindx/xFritchx
// e9a04cc5 ReadPinningTopology does, cores only) and the mask set with SetThreadGroupAffinity on processor group 0.

#include "video_core/gpu_thread_placement.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include "common/error.h"
#include "common/logging.h"
#include "common/thread.h"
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
        if (made.guest != 0) {
            Common::SetGpuExcludedAffinityMask(made.guest);
        }
        // Raise WDDM GPU scheduling priority class to HIGH (2) on Windows (Fritchii FRITCHII_GPU_PRIORITY=2).
        if (HMODULE gdi = GetModuleHandleW(L"gdi32.dll"); gdi != nullptr) {
            using SetGpuPriorityFn = long(WINAPI*)(HANDLE, int);
            if (auto fn = reinterpret_cast<SetGpuPriorityFn>(
                    reinterpret_cast<void*>(GetProcAddress(gdi, "D3DKMTSetProcessSchedulingPriorityClass")));
                fn != nullptr) {
                (void)fn(GetCurrentProcess(), 2);
            }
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
#endif
}

} // namespace VideoCommon::GpuThreadPlacement
