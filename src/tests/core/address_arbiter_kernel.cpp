// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>
#include "common/page_table.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_scheduler.h"
#include "core/hle/kernel/k_thread.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/svc.h"
#include "core/hle/kernel/svc_results.h"
#include "core/memory.h"

// Explicit opt-in: initializes guest kernel memory and real timers, without loading a game.
// Bodies in this TU and the linked kernel are compiled/run only by the user's tests.exe.
TEST_CASE("K1 kernel waits preserve timeout signal and termination", "[.][k1-kernel]") {
    using namespace Kernel;
    using namespace Kernel::Svc;
    Core::System system;
    system.Initialize();
    auto& kernel = system.Kernel();
    kernel.Initialize();
    system.CoreTiming().Pause(false);
    std::vector<Result> results;
    std::vector<bool> queued;
    alignas(4096) std::array<u8, 4096> backing{};
    auto process_thread = kernel.RunOnHostCoreProcess("K1 integration", [&] {
        auto& process = GetCurrentProcess(kernel);
        auto& table = process.GetPageTable().GetImpl();
        table.Resize(32, 12);
        // operator[] of the sparse table is const-only; production commits the region and writes through
        // GetUnchecked (core/memory.cpp ProtectRegion/WalkBlock).
        table.entries.CommitRegion(1, 2);
        table.entries.GetUnchecked(1).Store(false, Common::PageType::Memory, 0,
                                            reinterpret_cast<uintptr_t>(backing.data()) - 0x1000);
        process.GetMemory().SetCurrentPageTable(process);
        const u64 word = 0x1234567800000001ULL;
        std::memcpy(backing.data(), &word, sizeof(word));
        const auto type = ArbitrationType::WaitIfEqual64;
        results.push_back(WaitForAddress64(system, 0x1000, type, 1, 0));
        results.push_back(WaitForAddress64(system, 0x1000, type, word, 0));
        results.push_back(WaitForAddress64(system, 0x1004, type, word, 0));
        results.push_back(WaitForAddress64(system, 0x2000, type, word, 0));
        results.push_back(WaitForAddress64(system, 0x1000, ArbitrationType::WaitIfEqual, word, 0));
        // A positive timeout must really enqueue and then leave the arbiter tree.
        results.push_back(WaitForAddress64(system, 0x1000, type, word, 1'000'000));
        queued.push_back(GetCurrentThread(kernel).IsWaitingForAddressArbiter());
        for (bool terminate : {false, true}) {
            std::atomic<KThread*> waiter{};
            std::atomic<bool> done{};
            Result result = ResultUnknown;
            auto thread = kernel.RunOnHostCoreThread("K1 wait", [&] {
                auto* current = GetCurrentThreadPointer(kernel);
                // Transfer a reference to the observing thread before publishing the pointer.
                // RunOnHostCoreThread drops its own reference when this callback returns.
                if (!current->Open(kernel)) {
                    done.store(true, std::memory_order_release);
                    return;
                }
                waiter.store(current, std::memory_order_release);
                result = WaitForAddress64(system, 0x1000, type, word, -1);
                done.store(true, std::memory_order_release);
            });
            bool observed = false;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!done.load(std::memory_order_acquire)) {
                {
                    KScopedSchedulerLock lock(kernel);
                    auto* current = waiter.load(std::memory_order_acquire);
                    if (current && current->IsWaitingForAddressArbiter()) {
                        observed = true;
                        if (terminate) current->RequestTerminate(kernel);
                        else process.SignalAddressArbiter(0x1000, SignalType::Signal, 0, 1);
                        break;
                    }
                    if (current && std::chrono::steady_clock::now() > deadline) {
                        current->RequestTerminate(kernel);
                        break;
                    }
                }
                std::this_thread::yield();
            }
            thread.join();
            if (auto* current = waiter.load(std::memory_order_acquire)) current->Close(kernel);
            queued.push_back(observed);
            results.push_back(result);
        }
        table.entries.GetUnchecked(1).Store(false, Common::PageType::Unmapped, 0, 0);
    });
    process_thread.join();
    kernel.Shutdown();
    system.CoreTiming().Reset();
    REQUIRE(results.size() == 8);
    REQUIRE(results[0] == ResultInvalidState);
    REQUIRE(results[1] == ResultTimedOut);
    REQUIRE(results[2] == ResultInvalidAddress);
    REQUIRE(results[3] == ResultInvalidCurrentMemory);
    REQUIRE(results[4] == ResultTimedOut);
    REQUIRE(results[5] == ResultTimedOut);
    REQUIRE(results[6] == ResultSuccess);
    REQUIRE(results[7] == ResultTerminationRequested);
    REQUIRE(queued == std::vector<bool>{false, true, true});
}
