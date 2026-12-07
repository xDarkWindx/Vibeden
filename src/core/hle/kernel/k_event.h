// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>

#include "core/hle/kernel/k_readable_event.h"
#include "core/hle/kernel/slab_helpers.h"

namespace Kernel {

class KernelCore;
class KReadableEvent;
class KProcess;

class KEvent final : public KAutoObjectWithSlabHeapAndContainer<KEvent, KAutoObjectWithList> {
    KERNEL_AUTOOBJECT_TRAITS(KEvent, KAutoObject);

public:
    using OnSignalCallback = void (*)(void*);

    explicit KEvent(KernelCore& kernel);
    ~KEvent() override;

    void Initialize(KernelCore& kernel, KProcess* owner);

    void Finalize(KernelCore& kernel) override;

    bool IsInitialized() const override {
        return m_initialized;
    }

    uintptr_t GetPostDestroyArgument() const override {
        return reinterpret_cast<uintptr_t>(m_owner);
    }

    KProcess* GetOwner() const override {
        return m_owner;
    }

    KReadableEvent& GetReadableEvent() {
        return m_readable_event;
    }

    static void PostDestroy(KernelCore& kernel, uintptr_t arg);

    Result Signal(KernelCore& kernel);
    Result Clear(KernelCore& kernel);

    /// Registers a host callback invoked immediately outside KScopedSchedulerLock whenever
    /// Signal() succeeds (used by event-driven HLE services to react without polling).
    void SetOnSignalCallback(KernelCore& kernel, void* owner, OnSignalCallback callback);
    void ClearOnSignalCallback(KernelCore& kernel, void* owner);

    void OnReadableEventDestroyed() {
        m_readable_event_destroyed = true;
    }

private:
    KReadableEvent m_readable_event;
    KProcess* m_owner{};
    OnSignalCallback m_on_signal{};
    void* m_on_signal_owner{};
    std::atomic<u32> m_on_signal_active{0};
    bool m_initialized{};
    bool m_readable_event_destroyed{};
};

} // namespace Kernel
