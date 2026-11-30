// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/thread_budget.h"

#include <algorithm>
#include <mutex>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <pthread.h>
#include <time.h>
#define COMMON_THREAD_BUDGET_CLOCKID 1
#endif

// Own port of xDarkWindx/xFritchx c36d853 src/common/frame_budget.cpp (registration and Take); see the header for what
// differs.
namespace Common::ThreadBudget {
namespace {

struct Slot {
    bool used{};
    bool unreadable{}; ///< its CPU clock failed once: left out until the thread ends
    Group group{};
    /// A new value at each registration, renaming, or change of the CPU clock's unit: a reader that saw another value
    /// only takes a baseline from this slot (Reader::generation).
    std::uint64_t generation{};
    std::atomic<std::uint64_t> spin{}; ///< written by the thread (SpinEnd), read here
#ifdef _WIN32
    HANDLE handle{};
#elif defined(COMMON_THREAD_BUDGET_CLOCKID)
    clockid_t clock{};
#endif
};

struct Registry {
    std::mutex mutex;
    std::array<Slot, MaxThreads> slots{};
    std::uint64_t dropped{};
    std::uint64_t next_generation{1};
    Reader overlay; ///< the UI's reader (Take(), Reset())
#ifdef _WIN32
    /// Thread cycle counts follow the TSC on x64 Windows; if a share ever comes out well over 1 they do not on this
    /// machine, and the thread times are used from then on (15.6 ms steps: coarse, but fine over a 0.5 s window).
    bool cycles_bad{};
#endif
};

/// Never destroyed: threads may still leave (their guard takes the mutex) while the process exits.
Registry& GetRegistry() {
    static Registry* const registry = new Registry;
    return *registry;
}

void Release(Slot& slot) {
#ifdef _WIN32
    if (slot.handle != nullptr) {
        CloseHandle(slot.handle);
        slot.handle = nullptr;
    }
#endif
    slot.used = false;
}

/// Drops this thread's slot when the thread ends: no dead handle stays, and a thread of the next game gets a new
/// baseline instead of adding to the time of the one it replaces.
struct Guard {
    Slot* slot{};
    ~Guard() {
        Leave();
    }
    void Leave() {
        if (slot == nullptr) {
            return;
        }
        Detail::spin_ticks = nullptr;
        Registry& registry = GetRegistry();
        std::scoped_lock lock{registry.mutex};
        Release(*slot);
        slot = nullptr;
    }
};
thread_local Guard guard;

#ifdef _WIN32
std::uint64_t FileTimeValue(const FILETIME& time) {
    return (std::uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime;
}
#endif

/// The thread's CPU time: TSC cycles (Windows on x64, unless cycles_bad) or nanoseconds. False when it can't be read.
bool ReadCpu(const Registry& registry, const Slot& slot, std::uint64_t& value, bool& in_cycles) {
    in_cycles = false;
#ifdef _WIN32
#ifdef COMMON_THREAD_BUDGET_TSC
    if (!registry.cycles_bad) {
        ULONG64 cycles{};
        if (!QueryThreadCycleTime(slot.handle, &cycles)) {
            return false;
        }
        value = cycles;
        in_cycles = true;
        return true;
    }
#endif
    static_cast<void>(registry);
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetThreadTimes(slot.handle, &created, &exited, &kernel, &user)) {
        return false;
    }
    value = (FileTimeValue(kernel) + FileTimeValue(user)) * 100;
    return true;
#elif defined(COMMON_THREAD_BUDGET_CLOCKID)
    static_cast<void>(registry);
    timespec time{};
    if (clock_gettime(slot.clock, &time) != 0) {
        return false;
    }
    value = static_cast<std::uint64_t>(time.tv_sec) * 1'000'000'000ULL + static_cast<std::uint64_t>(time.tv_nsec);
    return true;
#else
    static_cast<void>(registry);
    static_cast<void>(slot);
    static_cast<void>(value);
    return false;
#endif
}

constexpr bool Supported() {
#if defined(_WIN32) || defined(COMMON_THREAD_BUDGET_CLOCKID)
    return true;
#else
    return false;
#endif
}

} // Anonymous namespace

bool GroupOf(const char* name, Group& group) {
    const std::string_view view{name};
    if (view == "GPU") {
        group = Group::Front;
    } else if (view == "GPUBack") {
        group = Group::Back;
    } else if (view == "GPURender") {
        group = Group::Render;
    } else if (view == "VulkanWorker") {
        group = Group::Worker;
    } else if (view == "GPUFencingThread") {
        group = Group::Fence;
    } else if (view.starts_with("CPUCore_") || view == "CPUThread") {
        group = Group::Game;
    } else {
        return false;
    }
    return true;
}

void RegisterThread(const char* name) {
    Group group{};
    const bool kept = GroupOf(name, group);
    if (guard.slot != nullptr) {
        // Named again: a new group starts a new baseline; a name outside the groups leaves.
        if (!kept) {
            guard.Leave();
            return;
        }
        Registry& registry = GetRegistry();
        std::scoped_lock lock{registry.mutex};
        guard.slot->group = group;
        guard.slot->generation = registry.next_generation++;
        return;
    }
    if (!kept || !Supported()) {
        return;
    }
#ifdef _WIN32
    HANDLE handle{};
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &handle,
                         THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0)) {
        Registry& registry = GetRegistry();
        std::scoped_lock lock{registry.mutex};
        ++registry.dropped;
        return;
    }
#elif defined(COMMON_THREAD_BUDGET_CLOCKID)
    clockid_t clock{};
    if (pthread_getcpuclockid(pthread_self(), &clock) != 0) {
        Registry& registry = GetRegistry();
        std::scoped_lock lock{registry.mutex};
        ++registry.dropped;
        return;
    }
#endif
    Registry& registry = GetRegistry();
    std::scoped_lock lock{registry.mutex};
    for (Slot& slot : registry.slots) {
        if (slot.used) {
            continue;
        }
        slot.used = true;
        slot.unreadable = false;
        slot.group = group;
        slot.generation = registry.next_generation++;
        slot.spin.store(0, std::memory_order_relaxed);
#ifdef _WIN32
        slot.handle = handle;
#elif defined(COMMON_THREAD_BUDGET_CLOCKID)
        slot.clock = clock;
#endif
        guard.slot = &slot;
        Detail::spin_ticks = &slot.spin;
        return;
    }
    ++registry.dropped;
#ifdef _WIN32
    CloseHandle(handle);
#endif
}

namespace {
Sample TakeLocked(Registry& registry, Reader& reader) {
    Sample sample;
    sample.supported = Supported();
    sample.dropped = registry.dropped;

    const auto wall = std::chrono::steady_clock::now();
    const std::uint64_t stamp = Detail::Stamp();
    const bool had_window = reader.started;
    const double wall_ns = std::chrono::duration<double, std::nano>(wall - reader.wall).count();
    const bool stamp_ok = stamp > reader.stamp;
    const double stamp_ticks = stamp_ok ? static_cast<double>(stamp - reader.stamp) : 0.0;
    reader.started = true;
    reader.wall = wall;
    reader.stamp = stamp;
    // At least 0.1 s: shorter windows are mostly the clocks' own steps.
    bool window_ok = had_window && wall_ns > 1e8 && stamp_ok;

    double max_cpu = 0;
    for (std::size_t index = 0; index < registry.slots.size(); ++index) {
        Slot& slot = registry.slots[index];
        if (!slot.used || slot.unreadable) {
            continue;
        }
        std::uint64_t cpu{};
        bool in_cycles{};
        if (!ReadCpu(registry, slot, cpu, in_cycles)) {
            // Counted once and left out until the thread ends (its guard frees the slot: freeing it here could hand it
            // to another thread while this one still adds its spin to it).
            ++registry.dropped;
            slot.unreadable = true;
            continue;
        }
        const std::uint64_t spin = slot.spin.load(std::memory_order_relaxed);
        const std::uint64_t previous_cpu = reader.last_cpu[index];
        const std::uint64_t previous_spin = reader.last_spin[index];
        // A thread this reader has not seen in the slot (new, renamed, or the clock's unit changed): a baseline only.
        const bool fresh = reader.generation[index] != slot.generation;
        reader.generation[index] = slot.generation;
        reader.last_cpu[index] = cpu;
        reader.last_spin[index] = spin;
        if (fresh || !window_ok || cpu < previous_cpu || spin < previous_spin) {
            continue;
        }
        ThreadShare& share = sample.threads[sample.count++];
        share.group = slot.group;
        share.cpu = static_cast<double>(cpu - previous_cpu) / (in_cycles ? stamp_ticks : wall_ns);
        share.spin = static_cast<double>(spin - previous_spin) / stamp_ticks;
        max_cpu = (std::max)(max_cpu, share.cpu);
    }
#if defined(_WIN32) && defined(COMMON_THREAD_BUDGET_TSC)
    if (max_cpu > 1.05 && !registry.cycles_bad) {
        // Cycle counts do not follow the TSC here: thread times from the next window on, from new baselines (for every
        // reader: each slot gets a new generation).
        registry.cycles_bad = true;
        for (Slot& slot : registry.slots) {
            slot.generation = registry.next_generation++;
        }
        window_ok = false;
    }
#else
    static_cast<void>(max_cpu);
#endif
    if (!window_ok) {
        sample.count = 0;
        return sample;
    }
    sample.valid = true;
    sample.seconds = wall_ns / 1e9;
    return sample;
}
} // Anonymous namespace

void Reset(Reader& reader) {
    Registry& registry = GetRegistry();
    std::scoped_lock lock{registry.mutex};
    reader.started = false;
}

void Reset() {
    Registry& registry = GetRegistry();
    std::scoped_lock lock{registry.mutex};
    registry.overlay.started = false;
}

Sample Take(Reader& reader) {
    Registry& registry = GetRegistry();
    std::scoped_lock lock{registry.mutex};
    return TakeLocked(registry, reader);
}

Sample Take() {
    Registry& registry = GetRegistry();
    std::scoped_lock lock{registry.mutex};
    return TakeLocked(registry, registry.overlay);
}

} // namespace Common::ThreadBudget
