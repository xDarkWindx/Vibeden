// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "common/assert.h"
#include "common/log_budget.h"
#include "common/logging.h"
#include "common/overflow.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/k_hardware_timer.h"
#include "core/hle/kernel/k_resource_limit.h"
#include "core/hle/kernel/svc_results.h"

namespace Kernel {
constexpr s64 DefaultTimeout = 10000000000; // 10 seconds

namespace {

constexpr const char* LimitableResourceName(LimitableResource which) {
    switch (which) {
    case LimitableResource::PhysicalMemoryMax:
        return "PhysicalMemoryMax";
    case LimitableResource::ThreadCountMax:
        return "ThreadCountMax";
    case LimitableResource::EventCountMax:
        return "EventCountMax";
    case LimitableResource::TransferMemoryCountMax:
        return "TransferMemoryCountMax";
    case LimitableResource::SessionCountMax:
        return "SessionCountMax";
    case LimitableResource::Count:
        break;
    }
    return "unknown";
}

// AGENTS.md 5.1: a refused reservation used to be silent, and a guest that does not check the result (or cannot
// recover) then crashes far away from the cause (an 8 GB memory layout on a 12 GB title showed only unmapped reads).
// Failure path only: the success path of Reserve does not reach this. Called with the values read under m_lock.
void ReportRefusedReservation(LimitableResource which, s64 requested, s64 current, s64 hint, s64 limit,
                              s64 peak, const char* why) {
    static Common::LogBudget budget{8};
    const Common::LogBudget::Note note = budget.Next();
    if (!note.log) {
        return;
    }
    if (which == LimitableResource::PhysicalMemoryMax) {
        LOG_ERROR(Kernel,
                  "Resource limit refused {}: requested {:#x} ({} MiB), current {:#x}, hint {:#x}, limit {:#x} "
                  "({} MiB), peak {:#x}, {}; memory_layout_mode={} (refusals this session: {})",
                  LimitableResourceName(which), requested, requested >> 20, current, hint, limit, limit >> 20,
                  peak, why, Settings::CanonicalizeEnum(Settings::values.memory_layout_mode.GetValue()),
                  note.total);
    } else {
        LOG_ERROR(Kernel,
                  "Resource limit refused {}: requested {}, current {}, hint {}, limit {}, peak {}, {} "
                  "(refusals this session: {})",
                  LimitableResourceName(which), requested, current, hint, limit, peak, why, note.total);
    }
}

} // namespace

KResourceLimit::KResourceLimit(KernelCore& kernel)
    : KAutoObjectWithSlabHeapAndContainer{kernel}
    , m_lock{kernel}
    , m_cond_var{kernel}
{}
KResourceLimit::~KResourceLimit() = default;

void KResourceLimit::Initialize() {}

void KResourceLimit::Finalize(KernelCore& kernel) {}

s64 KResourceLimit::GetLimitValue(LimitableResource which) const {
    const auto index = static_cast<std::size_t>(which);
    s64 value{};
    {
        KScopedLightLock lk{m_lock};
        value = m_limit_values[index];
        ASSERT(value >= 0);
        ASSERT(m_current_values[index] <= m_limit_values[index]);
        ASSERT(m_current_hints[index] <= m_current_values[index]);
    }
    return value;
}

s64 KResourceLimit::GetCurrentValue(LimitableResource which) const {
    const auto index = static_cast<std::size_t>(which);
    s64 value{};
    {
        KScopedLightLock lk{m_lock};
        value = m_current_values[index];
        ASSERT(value >= 0);
        ASSERT(m_current_values[index] <= m_limit_values[index]);
        ASSERT(m_current_hints[index] <= m_current_values[index]);
    }
    return value;
}

s64 KResourceLimit::GetPeakValue(LimitableResource which) const {
    const auto index = static_cast<std::size_t>(which);
    s64 value{};
    {
        KScopedLightLock lk{m_lock};
        value = m_peak_values[index];
        ASSERT(value >= 0);
        ASSERT(m_current_values[index] <= m_limit_values[index]);
        ASSERT(m_current_hints[index] <= m_current_values[index]);
    }
    return value;
}

s64 KResourceLimit::GetFreeValue(LimitableResource which) const {
    const auto index = static_cast<std::size_t>(which);
    s64 value{};
    {
        KScopedLightLock lk(m_lock);
        ASSERT(m_current_values[index] >= 0);
        ASSERT(m_current_values[index] <= m_limit_values[index]);
        ASSERT(m_current_hints[index] <= m_current_values[index]);
        value = m_limit_values[index] - m_current_values[index];
    }

    return value;
}

Result KResourceLimit::SetLimitValue(LimitableResource which, s64 value) {
    const auto index = static_cast<std::size_t>(which);
    KScopedLightLock lk(m_lock);
    R_UNLESS(m_current_values[index] <= value, ResultInvalidState);

    m_limit_values[index] = value;
    m_peak_values[index] = m_current_values[index];

    R_SUCCEED();
}

bool KResourceLimit::Reserve(KernelCore& kernel, LimitableResource which, s64 value) {
    return Reserve(kernel, which, value, kernel.HardwareTimer().GetTick() + DefaultTimeout);
}

bool KResourceLimit::Reserve(KernelCore& kernel, LimitableResource which, s64 value, s64 timeout) {
    ASSERT(value >= 0);
    const auto index = static_cast<std::size_t>(which);
    KScopedLightLock lk(m_lock);

    ASSERT(m_current_hints[index] <= m_current_values[index]);
    if (m_current_hints[index] >= m_limit_values[index]) {
        ReportRefusedReservation(which, value, m_current_values[index], m_current_hints[index],
                                 m_limit_values[index], m_peak_values[index], "limit already reached");
        return false;
    }

    // Loop until we reserve or run out of time.
    while (true) {
        ASSERT(m_current_values[index] <= m_limit_values[index]);
        ASSERT(m_current_hints[index] <= m_current_values[index]);

        // If we would overflow, don't allow to succeed.
        if (Common::WrappingAdd(m_current_values[index], value) <= m_current_values[index]) {
            break;
        }

        if (m_current_values[index] + value <= m_limit_values[index]) {
            m_current_values[index] += value;
            m_current_hints[index] += value;
            m_peak_values[index] = (std::max)(m_peak_values[index], m_current_values[index]);
            return true;
        }

        if (m_current_hints[index] + value <= m_limit_values[index] &&
            (timeout < 0 || kernel.HardwareTimer().GetTick() < timeout)) {
            m_waiter_count++;
            m_cond_var.Wait(std::addressof(m_lock), timeout, false);
            m_waiter_count--;
        } else {
            break;
        }
    }

    ReportRefusedReservation(which, value, m_current_values[index], m_current_hints[index],
                             m_limit_values[index], m_peak_values[index],
                             "does not fit (or timed out waiting for releases)");
    return false;
}

void KResourceLimit::Release(KernelCore& kernel, LimitableResource which, s64 value) {
    Release(kernel, which, value, value);
}

void KResourceLimit::Release(KernelCore& kernel, LimitableResource which, s64 value, s64 hint) {
    ASSERT(value >= 0);
    ASSERT(hint >= 0);

    const auto index = static_cast<std::size_t>(which);
    KScopedLightLock lk(m_lock);
    ASSERT(m_current_values[index] <= m_limit_values[index]);
    ASSERT(m_current_hints[index] <= m_current_values[index]);
    ASSERT(value <= m_current_values[index]);
    ASSERT(hint <= m_current_hints[index]);

    m_current_values[index] -= value;
    m_current_hints[index] -= hint;

    if (m_waiter_count != 0) {
        m_cond_var.Broadcast();
    }
}

KResourceLimit* CreateResourceLimitForProcess(Core::System& system, s64 physical_memory_size) {
    auto* resource_limit = KResourceLimit::Create(system.Kernel());
    resource_limit->Initialize();

    // Initialize default resource limit values.
    // TODO(bunnei): These values are the system defaults, the limits for service processes are
    // lower. These should use the correct limit values.

    ASSERT(resource_limit->SetLimitValue(LimitableResource::PhysicalMemoryMax, physical_memory_size)
               .IsSuccess());
    ASSERT(resource_limit->SetLimitValue(LimitableResource::ThreadCountMax, 800).IsSuccess());
    ASSERT(resource_limit->SetLimitValue(LimitableResource::EventCountMax, 900).IsSuccess());
    ASSERT(
        resource_limit->SetLimitValue(LimitableResource::TransferMemoryCountMax, 200).IsSuccess());
    ASSERT(resource_limit->SetLimitValue(LimitableResource::SessionCountMax, 1133).IsSuccess());

    return resource_limit;
}

} // namespace Kernel
