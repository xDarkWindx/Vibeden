// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "video_core/memory_manager.h"
namespace Tegra::Memory {
enum class GuestMemoryFlags { SafeRead, UnsafeRead };
template<class T, GuestMemoryFlags Flags> class GpuGuestMemory {
public:
    template<class Buffer> GpuGuestMemory(Tegra::MemoryManager& m,u64 address,u64 count,Buffer*) : pointer{reinterpret_cast<T*>(m.data.data()+address)}, count{count} { ++m.guest_reads; }
    T* data() { return pointer; } size_t size() { return count; }
private: T* pointer; size_t count;
};
}
