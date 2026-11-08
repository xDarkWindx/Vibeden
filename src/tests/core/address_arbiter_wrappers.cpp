// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <bit>
#ifdef K1_WRAPPER_EXTRACT
#include "core/hle/kernel/svc_types.h"
#include "core/hle/result.h"
namespace Core { class System {}; }
#else
#include "core/arm/arm_interface.h"
#include "core/core.h"
#include "core/hle/kernel/k_process.h"
#include "core/hle/kernel/k_thread.h"
#include "core/memory.h"
#include "core/hle/kernel/svc.h"
#endif

namespace Kernel::Svc {
namespace {
struct CapturedWait {
    u64 address;
    ArbitrationType type;
    s64 value;
    s64 timeout;
} captured{};
}
Result CaptureK1Wait64(Core::System&, u64 address, ArbitrationType type, s64 value, s64 timeout) {
    captured = {address, type, value, timeout};
    return ResultSuccess;
}
Result CaptureK1Wait32(Core::System&, u32 address, ArbitrationType type, s64 value, s64 timeout) {
    captured = {address, type, value, timeout};
    return ResultSuccess;
}
}

// Compile the actual wrapper bodies, not a hand-written decoder. Only their downstream
// SVC target is intercepted: a register transport test needs no initialized guest or GPU.
// Call is renamed because the regular core library already exports that entry point.
// This TU is deliberately Windows/tests.exe only (AGENTS.md 6).
#define WaitForAddress64 CaptureK1Wait64
#define WaitForAddress64From32 CaptureK1Wait32
#define Call K1UnusedSvcDispatch
#ifdef K1_WRAPPER_EXTRACT
#include "k1_wrappers.h"
#else
#include "core/hle/kernel/svc.cpp"
#endif
#undef Call
#undef WaitForAddress64From32
#undef WaitForAddress64

TEST_CASE("K1 real lp64 wrapper preserves X2 and timeout", "[k1-wrapper]") {
    Core::System system;
    for (const u64 value : {0x1234567800000001ULL, 0x8000000000000000ULL, ~0ULL}) {
        std::array<u64, 8> args{0x1000, 3, value, ~0ULL};
        Kernel::Svc::SvcWrap_WaitForAddress64(system, args);
        REQUIRE(args[0] == 0);
        REQUIRE(Kernel::Svc::captured.address == 0x1000);
        REQUIRE(Kernel::Svc::captured.type == Kernel::Svc::ArbitrationType::WaitIfEqual64);
        REQUIRE(std::bit_cast<u64>(Kernel::Svc::captured.value) == value);
        REQUIRE(Kernel::Svc::captured.timeout == -1);
    }
}
TEST_CASE("K1 real ilp32 wrapper gathers value r2 r3 and timeout r4 r5", "[k1-wrapper]") {
    Core::System system;
    std::array<u64, 8> args{0x1000, 3, 0xdeadbeef00000001ULL, 0xdeadbeef87654321ULL,
                           0xdeadbeeffffffffeULL, 0xdeadbeefffffffffULL};
    Kernel::Svc::SvcWrap_WaitForAddress64From32(system, args);
    REQUIRE(args[0] == 0);
    REQUIRE(Kernel::Svc::captured.address == 0x1000);
    REQUIRE(Kernel::Svc::captured.type == Kernel::Svc::ArbitrationType::WaitIfEqual64);
    REQUIRE(std::bit_cast<u64>(Kernel::Svc::captured.value) == 0x8765432100000001ULL);
    REQUIRE(Kernel::Svc::captured.timeout == -2);
}
