// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <string>
#include <tuple>
#include "common/cpu_features.h"
#include "common/cpu_features.h"

#ifdef _WIN32
#include "common/windows/timer_resolution.h"
#endif

#include "common/error.h"
#include "common/logging.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "core/core_timing.h"
#include "core/timing_thread_stop.h"
#include "core/policy_registry.h"
#include "core/hardware_properties.h"

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#endif

#ifdef _WIN32
// Last, after every project header: <windows.h> defines CreateEvent as CreateEventW, which would rename
// Core::Timing::CreateEvent in this translation unit only and break the link with its callers.
#include <windows.h>
#undef CreateEvent
#endif

namespace Core::Timing {

namespace {

// Experiment (docs/critical-path-study.md 10.128 E3): EDEN_HOST_TIMING_CPU=N pins the calling thread to logical CPU N
// (processor group 0, as gpu_thread_placement=pin does). It must run inside the HostTiming thread itself, at its start:
// the process-wide CPU sets of EDEN_GPU_CPU_SETS (10.117) never reached this thread because it exists first.
void PinHostTimingFromEnv() {
    const char* const text = std::getenv("EDEN_HOST_TIMING_CPU");
    if (text == nullptr) {
        return;
    }
    char* end = nullptr;
    const long cpu = std::strtol(text, &end, 10);
    // Plain decimal only: strtol alone would take blanks and signs, and "3x" as 3.
    if (text[0] < '0' || text[0] > '9' || end == text || *end != '\0' || cpu < 0 || cpu > 63) {
        LOG_ERROR(Core, "EDEN_HOST_TIMING_CPU=\"{}\" is not an integer from 0 to 63: HostTiming not pinned", text);
        return;
    }
#ifdef _WIN32
    GROUP_AFFINITY affinity{};
    affinity.Mask = static_cast<KAFFINITY>(1ULL << cpu);
    affinity.Group = 0;
    if (!SetThreadGroupAffinity(GetCurrentThread(), &affinity, nullptr)) {
        LOG_WARNING(Core, "EDEN_HOST_TIMING_CPU={}: HostTiming not pinned: {}", cpu, Common::GetLastErrorMsg());
        return;
    }
    LOG_INFO(Core, "EDEN_HOST_TIMING_CPU={}: HostTiming pinned to logical CPU {} (group 0)", cpu, cpu);
#else
    LOG_WARNING(Core, "EDEN_HOST_TIMING_CPU={}: not supported here, only Windows pins HostTiming", cpu);
#endif
}

inline void SpinPause() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    _mm_pause();
#elif defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    asm volatile("yield");
#endif
}

// Precise guest timer spin tail (adapted from Fritchii EXP75 + Lichii #1733 20% budget).
// Prevents OS timer tick quantization from stretching short guest sleeps (100 us..1 ms) while
// capping CPU burn with a token bucket so long polls/freezes never saturate a core.
s64 PreciseTimerSpinNs() {
    static const s64 ns = [] {
        const char* val = std::getenv("EDEN_PRECISE_TIMER_SPIN_US");
        const long long us = (val != nullptr && *val != '\0') ? std::strtoll(val, nullptr, 10) : 600LL;
        return us > 0 ? static_cast<s64>(us) * 1000 : s64{0};
    }();
    return ns;
}

int HostTimingSpinBudgetPercent() {
    static const int pct = [] {
        const char* val = std::getenv("EDEN_HOSTTIMING_SPIN_BUDGET");
        const int v = (val != nullptr && *val != '\0') ? std::atoi(val) : 20;
        return std::clamp(v, 0, 100);
    }();
    return pct;
}

bool HostTimingCriticalPriority() {
    static const bool crit = [] {
        const char* val = std::getenv("EDEN_HOSTTIMING_CRITICAL");
        return val == nullptr || *val == '\0' || val[0] != '0';
    }();
    return crit;
}

constexpr s64 kSpinBurstNs = 2'000'000;

} // namespace

constexpr s64 MAX_SLICE_LENGTH = 10000;

constexpr u32 CPU_CLOCK_BASE_MHZ = 1020;
constexpr u32 CPU_CLOCK_BOOST_MHZ = 1734;
constexpr u32 CPU_CLOCK_OVERCLOCK_MHZ = 2040;

constexpr u32 CpuClockTargetMhz(Settings::CpuClock clock) {
    switch (clock) {
    case Settings::CpuClock::Boost:
        return CPU_CLOCK_BOOST_MHZ;
    case Settings::CpuClock::Overclock:
        return CPU_CLOCK_OVERCLOCK_MHZ;
    default:
        return CPU_CLOCK_BASE_MHZ;
    }
}

std::shared_ptr<EventType> CreateEvent(std::string name, TimedCallback&& callback) {
    return std::make_shared<EventType>(std::move(callback), std::move(name));
}

struct CoreTiming::Event {
    s64 time;
    u64 fifo_order;
    std::weak_ptr<EventType> type;
    s64 reschedule_time;
    heap_t::handle_type handle{};

    // Sort by time, unless the times are the same, in which case sort by
    // the order added to the queue
    friend bool operator>(const Event& left, const Event& right) {
        return std::tie(left.time, left.fifo_order) > std::tie(right.time, right.fifo_order);
    }

    friend bool operator<(const Event& left, const Event& right) {
        return std::tie(left.time, left.fifo_order) < std::tie(right.time, right.fifo_order);
    }
};

CoreTiming::CoreTiming() : guest_counter_plain{Policy::Session().guest_counter_plain} {}
CoreTiming::~CoreTiming() {
    Reset();
#ifdef _WIN32
    Common::Windows::CloseWaitHandle(wake_handle);
    wake_handle = nullptr;
#endif
}

void CoreTiming::Wake() {
    wake_count.fetch_add(1, std::memory_order_release);
    event.Set();
#ifdef _WIN32
    Common::Windows::SignalWakeEvent(wake_handle);
#endif
}

void CoreTiming::Initialize(std::function<void()>&& on_thread_init_) {
    Reset();
    on_thread_init = std::move(on_thread_init_);
    event_fifo_id = 0;
    cpu_ticks = 0;
    if (is_multicore) {
#ifdef _WIN32
        if (wake_handle == nullptr) {
            wake_handle = Common::Windows::CreateWakeEvent();
        }
#endif
        timer_thread = std::jthread([this](std::stop_token stop_token) {
            Common::SetCurrentThreadName("HostTiming");
            const bool critical_prio = HostTimingCriticalPriority();
            Common::SetCurrentThreadPriority(critical_prio ? Common::ThreadPriority::Critical
                                                           : Common::ThreadPriority::VeryHigh);
            Common::SetCurrentThreadToPerformanceCores();
            PinHostTimingFromEnv();
            on_thread_init();
#ifdef _WIN32
            const char* const hires_switch = std::getenv("EDEN_HIRES_CLOCK");
            void* const hires_timer = (hires_switch != nullptr && hires_switch[0] == '0')
                                          ? nullptr
                                          : Common::Windows::CreateHighResolutionTimer();
            SCOPE_EXIT {
                Common::Windows::CloseWaitHandle(hires_timer);
            };
#endif
            const s64 spin_window = PreciseTimerSpinNs();
            const int spin_budget_pct = HostTimingSpinBudgetPercent();
#ifdef _WIN32
            const char* const hires_label = hires_timer != nullptr ? "on" : "off";
#else
            const char* const hires_label = "n/a";
#endif
            LOG_INFO(Core,
                     "[HostTiming] hires_timer={} spin_us={} spin_budget={}% priority={}",
                     hires_label, spin_window / 1000, spin_budget_pct,
                     critical_prio ? "critical" : "very_high");
            has_started = true;
            const bool has_host_timing_cpu_pin = std::getenv("EDEN_HOST_TIMING_CPU") != nullptr;
            u64 applied_gpu_exclude_mask = 0;
            s64 spin_budget_ns = kSpinBurstNs;
            s64 spin_budget_at = 0;

            // base frequency in MHz: 1ns (10^-9) = 1GHz (10^9)
            while (!stop_token.stop_requested()) {
                while (!paused && !stop_token.stop_requested()) {
                    if (!has_host_timing_cpu_pin) {
                        const u64 mask = Common::GetGpuExcludedAffinityMask();
                        if (mask != 0 && mask != applied_gpu_exclude_mask) {
                            Common::ApplyGpuExcludedAffinityMask();
                            applied_gpu_exclude_mask = mask;
                        }
                    }
                    paused_set = false;
                    const u32 wake_before = wake_count.load(std::memory_order_acquire);
                    if (auto const next_time = Advance(); next_time) {
                        const s64 now_ns = GetGlobalTimeNs().count();
                        // There are more events left in the queue, wait until the next event.
                        s64 wait_time = *next_time - now_ns;
                        if (spin_window > 0 && wait_time > 0 &&
                            next_precise_ns != (std::numeric_limits<s64>::max)()) {
                            const s64 precise_in = next_precise_ns - now_ns;
                            s64 spin_ns = spin_window;
                            if (spin_budget_pct > 0) {
                                if (spin_budget_at != 0) {
                                    spin_budget_ns = (std::min)(
                                        kSpinBurstNs,
                                        spin_budget_ns + (now_ns - spin_budget_at) * spin_budget_pct / 100);
                                }
                                spin_budget_at = now_ns;
                                spin_ns = std::clamp<s64>(spin_budget_ns, 0, spin_window);
                            } else {
                                spin_budget_ns = kSpinBurstNs;
                                spin_budget_at = 0;
                            }
                            if (precise_in <= spin_ns) {
                                s64 spun_until = now_ns;
                                while ((spun_until = GetGlobalTimeNs().count()) < *next_time &&
                                       wake_count.load(std::memory_order_acquire) == wake_before &&
                                       !paused && !stop_token.stop_requested()) {
                                    SpinPause();
                                }
                                spin_budget_ns -= spun_until - now_ns;
                                continue;
                            }
                            wait_time = (std::min)(wait_time, precise_in - spin_ns);
                        }
                        if (wait_time > 0 && wake_count.load(std::memory_order_acquire) == wake_before &&
                            !paused && !stop_token.stop_requested()) {
#ifdef _WIN32
                            if (!Common::Windows::WaitHighResolution(
                                    hires_timer, wake_handle, std::chrono::nanoseconds(wait_time)))
#endif
                                event.WaitFor(std::chrono::nanoseconds(wait_time));
                        }
                    } else {
                        // Queue is empty, wait until another event is scheduled and signals us to
                        // continue.
                        wait_set = true;
                        if (wake_count.load(std::memory_order_acquire) == wake_before &&
                            !paused && !stop_token.stop_requested()) {
                            event.Wait();
                        }
                    }
                    wait_set = false;
                }
                paused_set = true;
                pause_event.Wait();
            }
        });
    }
}

void CoreTiming::ClearPendingEvents() {
    std::scoped_lock lock{advance_lock, basic_lock};
    event_queue.clear();
    Wake();
}

void CoreTiming::Pause(bool is_paused) {
    paused = is_paused;
    pause_event.Set();

    if (!is_paused) {
        pause_end_time = GetGlobalTimeNs().count();
    }
}

void CoreTiming::SyncPause(bool is_paused) {
    if (is_paused == paused && paused_set == paused) {
        return;
    }

    Pause(is_paused);
    if (timer_thread.joinable()) {
        if (!is_paused) {
            pause_event.Set();
        }
        Wake();
        while (paused_set != is_paused)
            ;
    }

    if (!is_paused) {
        pause_end_time = GetGlobalTimeNs().count();
    }
}

bool CoreTiming::IsRunning() const {
    return !paused_set;
}

bool CoreTiming::HasPendingEvents() const {
    std::scoped_lock lock{basic_lock};
    return !(wait_set && event_queue.empty());
}

void CoreTiming::ScheduleEvent(std::chrono::nanoseconds ns_into_future,
                               const std::shared_ptr<EventType>& event_type, bool absolute_time) {
    {
        std::scoped_lock scope{basic_lock};
        const auto next_time{absolute_time ? ns_into_future : GetGlobalTimeNs() + ns_into_future};

        auto h{event_queue.emplace(Event{next_time.count(), event_fifo_id++, event_type, 0})};
        (*h).handle = h;
    }

    Wake();
}

void CoreTiming::ScheduleLoopingEvent(std::chrono::nanoseconds start_time,
                                      std::chrono::nanoseconds resched_time,
                                      const std::shared_ptr<EventType>& event_type,
                                      bool absolute_time) {
    {
        std::scoped_lock scope{basic_lock};
        const auto next_time{absolute_time ? start_time : GetGlobalTimeNs() + start_time};

        auto h{event_queue.emplace(
            Event{next_time.count(), event_fifo_id++, event_type, resched_time.count()})};
        (*h).handle = h;
    }

    Wake();
}

void CoreTiming::UnscheduleEvent(const std::shared_ptr<EventType>& event_type,
                                 UnscheduleEventType type) {
    {
        std::scoped_lock lk{basic_lock};

        std::vector<heap_t::handle_type> to_remove;
        for (auto itr = event_queue.begin(); itr != event_queue.end(); itr++) {
            const Event& e = *itr;
            if (e.type.lock().get() == event_type.get()) {
                to_remove.push_back(itr->handle);
            }
        }

        for (auto& h : to_remove) {
            event_queue.erase(h);
        }

        event_type->sequence_number++;
    }

    // Force any in-progress events to finish
    if (type == UnscheduleEventType::Wait) {
        std::scoped_lock lk{advance_lock};
    }
}

static u64 GetNextTickCount(u64 next_ticks) {
    if (Settings::values.use_custom_cpu_ticks.GetValue()) {
        return Settings::values.cpu_ticks.GetValue();
    }
    return next_ticks;
}

void CoreTiming::AddTicks(u64 ticks_to_add) {
    const u64 ticks = GetNextTickCount(ticks_to_add);
    cpu_ticks += ticks;
    downcount -= static_cast<s64>(ticks);
}

void CoreTiming::Idle() {
    AddTicks(1000U);
}

void CoreTiming::ResetTicks() {
    downcount = MAX_SLICE_LENGTH;
}

u64 CoreTiming::GetClockTicks() const {
    return ScaleClockTicks(is_multicore ? Common::g_wall_clock.GetCNTPCT()
                                        : Common::WallClock::CPUTickToCNTPCT(cpu_ticks));
}

u64 CoreTiming::GetGuestClockTicks() const {
    if (!is_multicore) {
        return ScaleClockTicks(Common::WallClock::CPUTickToCNTPCT(cpu_ticks));
    }
    return ScaleClockTicks(guest_counter_plain ? Common::g_wall_clock.GetGuestCNTPCT()
                                               : Common::g_wall_clock.GetCNTPCT());
}

u64 CoreTiming::ScaleClockTicks(u64 fres) const {
    if (const u32 target = CpuClockTargetMhz(Settings::values.cpu_clock.GetValue());
        target != CPU_CLOCK_BASE_MHZ) {
        fres = fres * target / CPU_CLOCK_BASE_MHZ;
    }
    if (::Settings::values.sync_core_speed.GetValue()) {
        auto const ticks = f64(fres);
        auto const speed_limit = f64(Settings::SpeedLimit()) * 0.01;
        return u64(ticks / speed_limit);
    }
    return fres;
}

u64 CoreTiming::GetGPUTicks() const {
    return is_multicore
        ? Common::g_wall_clock.GetGPUTick()
        : Common::WallClock::CPUTickToGPUTick(cpu_ticks);
}

std::optional<s64> CoreTiming::Advance() {
    std::scoped_lock lock{advance_lock, basic_lock};
    global_timer = GetGlobalTimeNs().count();

    while (!event_queue.empty() && event_queue.top().time <= global_timer) {
        const Event& evt = event_queue.top();

        if (const auto event_type{evt.type.lock()}) {
            const auto evt_time = evt.time;
            const auto evt_sequence_num = event_type->sequence_number;

            if (evt.reschedule_time == 0) {
                event_queue.pop();

                basic_lock.unlock();

                event_type->callback(
                    evt_time, std::chrono::nanoseconds{GetGlobalTimeNs().count() - evt_time});

                basic_lock.lock();
            } else {
                basic_lock.unlock();

                const auto new_schedule_time{event_type->callback(
                    evt_time, std::chrono::nanoseconds{GetGlobalTimeNs().count() - evt_time})};

                basic_lock.lock();

                if (evt_sequence_num != event_type->sequence_number) {
                    // Heap handle is invalidated after external modification.
                    continue;
                }

                const auto next_schedule_time{new_schedule_time.has_value()
                                                  ? new_schedule_time.value().count()
                                                  : evt.reschedule_time};

                // If this event was scheduled into a pause, its time now is going to be way
                // behind. Re-set this event to continue from the end of the pause.
                auto next_time{evt.time + next_schedule_time};
                if (evt.time < pause_end_time) {
                    next_time = pause_end_time + next_schedule_time;
                }

                event_queue.update(evt.handle, Event{next_time, event_fifo_id++, evt.type,
                                                     next_schedule_time, evt.handle});
            }
        } else {
            // Drop due events whose owner expired so the timer thread never spins on them.
            event_queue.pop();
        }

        global_timer = GetGlobalTimeNs().count();
    }

    next_precise_ns = (std::numeric_limits<s64>::max)();
    if (!event_queue.empty()) {
        for (const Event& e : event_queue) {
            if (e.time < next_precise_ns) {
                if (const auto t = e.type.lock(); t && t->precise) {
                    next_precise_ns = e.time;
                }
            }
        }
        return event_queue.top().time;
    } else {
        return std::nullopt;
    }
}

void CoreTiming::Reset() {
    paused = true;
    // Stop requested before the wake (timing_thread_stop.h): also signal the Windows high-res wait handle.
    if (timer_thread.joinable()) {
        timer_thread.request_stop();
        pause_event.Set();
        Wake();
        timer_thread.join();
    }
    has_started = false;
}

/// @brief Returns current time in nanoseconds.
std::chrono::nanoseconds CoreTiming::GetGlobalTimeNs() const noexcept {
    return is_multicore
        ? Common::g_wall_clock.GetTimeNS()
        : std::chrono::nanoseconds{Common::WallClock::CPUTickToNS(cpu_ticks)};
}

/// @brief Returns current time in microseconds.
std::chrono::microseconds CoreTiming::GetGlobalTimeUs() const noexcept {
    return is_multicore
        ? Common::g_wall_clock.GetTimeUS()
        : std::chrono::microseconds{Common::WallClock::CPUTickToUS(cpu_ticks)};
}

#ifdef _WIN32
void CoreTiming::SetTimerResolutionNs(std::chrono::nanoseconds ns) {
    timer_resolution_ns = ns.count();
}
#endif

} // namespace Core::Timing
