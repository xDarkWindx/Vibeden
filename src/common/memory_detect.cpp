// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef _WIN32
// clang-format off
#include <windows.h>
#include <sysinfoapi.h>
// clang-format on
#else
#include <sys/types.h>
#if defined(__APPLE__) || defined(__FreeBSD__)
#include <sys/sysctl.h>
#elif defined(__linux__)
#include <sys/sysinfo.h>
#else
#include <unistd.h>
#endif
#endif

#include <atomic>
#include <bit>
#include <chrono>
#include <mutex>
#include <new>

#include "common/commit_wait.h"
#include "common/logging.h"
#include "common/memory_detect.h"

namespace Common {

// Detects the RAM and Swapfile sizes
static MemoryInfo Detect() {
    MemoryInfo mem_info{};

#ifdef _WIN32
    MEMORYSTATUSEX memorystatus;
    memorystatus.dwLength = sizeof(memorystatus);
    GlobalMemoryStatusEx(&memorystatus);
    mem_info.TotalPhysicalMemory = memorystatus.ullTotalPhys;
    mem_info.TotalSwapMemory = memorystatus.ullTotalPageFile - mem_info.TotalPhysicalMemory;
#elif defined(__APPLE__)
    u64 ramsize;
    struct xsw_usage vmusage;
    std::size_t sizeof_ramsize = sizeof(ramsize);
    std::size_t sizeof_vmusage = sizeof(vmusage);
    // hw and vm are defined in sysctl.h
    // https://github.com/apple/darwin-xnu/blob/master/bsd/sys/sysctl.h#L471
    // sysctlbyname(const char *, void *, size_t *, void *, size_t);
    sysctlbyname("hw.memsize", &ramsize, &sizeof_ramsize, nullptr, 0);
    sysctlbyname("vm.swapusage", &vmusage, &sizeof_vmusage, nullptr, 0);
    mem_info.TotalPhysicalMemory = ramsize;
    mem_info.TotalSwapMemory = vmusage.xsu_total;
#elif defined(__FreeBSD__)
    u_long physmem, swap_total;
    std::size_t sizeof_u_long = sizeof(u_long);
    // sysctlbyname(const char *, void *, size_t *, const void *, size_t);
    sysctlbyname("hw.physmem", &physmem, &sizeof_u_long, nullptr, 0);
    sysctlbyname("vm.swap_total", &swap_total, &sizeof_u_long, nullptr, 0);
    mem_info.TotalPhysicalMemory = physmem;
    mem_info.TotalSwapMemory = swap_total;
#elif defined(__linux__)
    struct sysinfo meminfo;
    sysinfo(&meminfo);
    mem_info.TotalPhysicalMemory = meminfo.totalram;
    mem_info.TotalSwapMemory = meminfo.totalswap;
#else
    mem_info.TotalPhysicalMemory = sysconf(_SC_PHYS_PAGES) * sysconf(_SC_PAGE_SIZE);
    mem_info.TotalSwapMemory = 0;
#endif

    return mem_info;
}

const MemoryInfo& GetMemInfo() {
    static MemoryInfo mem_info = Detect();
    return mem_info;
}

#ifdef _WIN32
std::optional<u64> GetSystemCommitRoom() {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) {
        return std::nullopt;
    }
    return static_cast<u64>(status.ullAvailPageFile);
}

void* CommitPagesWaiting(void* address, u64 bytes, unsigned long alloc_type, unsigned long protect, bool quiet) {
    void* result = nullptr;
    const CommitWait::Outcome outcome = CommitWait::CommitWaitLoop(
        [&]() -> u32 {
            result = VirtualAlloc(address, bytes, alloc_type, protect);
            return result != nullptr ? 0u : static_cast<u32>(GetLastError());
        },
        [](u64 ms) { Sleep(static_cast<DWORD>(ms)); });
    if (!outcome.success) {
        SetLastError(outcome.error); // the caller's own message reads the error of the last attempt
    }
    if (outcome.waited_ms != 0 && !quiet) {
        static std::atomic<u64> waits{};
        if (const u64 count = ++waits; count <= 8 || std::has_single_bit(count)) {
            LOG_WARNING(HW_Memory, "Commit limit: waited {} ms for {:#x} bytes, {} ({} so far)", outcome.waited_ms, bytes,
                        outcome.success ? "then it succeeded" : "and it still failed", count);
        }
    }
    return result;
}

namespace {
void CommitLimitNewHandler() {
    // One window per thread: no shared state, no lock, no allocation (A6-B3).
    thread_local CommitWait::NewHandlerWindow window;
    thread_local bool in_log = false;
    const auto now_ms = static_cast<u64>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
    if (window.Step(now_ms, GetSystemCommitRoom()) == CommitWait::NewHandlerWindow::Decision::Retry) {
        Sleep(static_cast<DWORD>(CommitWait::RetryIntervalMs));
        return; // operator new tries again
    }
    if (!in_log) { // the log may allocate, and so come back here
        in_log = true;
        LOG_CRITICAL(HW_Memory, "Out of memory: waited for the commit limit and gave up, throwing std::bad_alloc");
        in_log = false;
    }
    throw std::bad_alloc{};
}
} // namespace

void InstallCommitLimitNewHandler() {
    static std::once_flag flag;
    std::call_once(flag, [] { std::set_new_handler(&CommitLimitNewHandler); });
}
#endif

} // namespace Common
