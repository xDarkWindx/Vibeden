// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Lote A of docs/architecture-plan.md 14 (A3, A4): the cooldown of the staging release and the sampler fallback choice.

#include <catch2/catch_test_macros.hpp>

#include "video_core/vulkan_common/oom_fallback.h"

namespace F = Vulkan::OomFallback;

TEST_CASE("oom fallback A3: which results are memory pressure", "[oom-fallback]") {
    CHECK(F::IsMemoryPressure(F::ErrorOutOfHostMemory));
    CHECK(F::IsMemoryPressure(F::ErrorOutOfDeviceMemory));
    CHECK_FALSE(F::IsMemoryPressure(F::ErrorTooManyObjects));
    CHECK_FALSE(F::IsMemoryPressure(0));      // VK_SUCCESS
    CHECK_FALSE(F::IsMemoryPressure(-4));     // VK_ERROR_DEVICE_LOST
}

TEST_CASE("oom fallback A3: the release fires first, then at most once per second", "[oom-fallback]") {
    F::ReleaseCooldown cooldown;
    CHECK(cooldown.TryFire(5000)); // first
    CHECK_FALSE(cooldown.TryFire(5000));
    CHECK_FALSE(cooldown.TryFire(5999));
    CHECK(cooldown.TryFire(6000)); // exactly the interval
    CHECK_FALSE(cooldown.TryFire(6999)); // measured from the firing, not from the refusals
    CHECK(cooldown.TryFire(7000));
    CHECK_FALSE(cooldown.TryFire(100)); // a clock that went back never fires
}

TEST_CASE("oom fallback A3: a firing at time zero is not mistaken for never", "[oom-fallback]") {
    F::ReleaseCooldown cooldown;
    CHECK(cooldown.TryFire(0));
    CHECK_FALSE(cooldown.TryFire(0));
    CHECK_FALSE(cooldown.TryFire(999));
    CHECK(cooldown.TryFire(1000));
}

TEST_CASE("oom fallback A4: eligible results borrow, others rethrow", "[oom-fallback]") {
    int a = 0;
    int b = 0;
    int* const existing = &a;
    int* const spare = &b;
    for (const F::Result result : {F::ErrorTooManyObjects, F::ErrorOutOfHostMemory, F::ErrorOutOfDeviceMemory}) {
        CHECK(F::SelectFallbackSampler(result, true, existing, spare) == existing);
    }
    CHECK(F::SelectFallbackSampler(-4, true, existing, spare) == nullptr);  // device lost
    CHECK(F::SelectFallbackSampler(-3, true, existing, spare) == nullptr);  // initialization failed
    CHECK(F::SelectFallbackSampler(0, true, existing, spare) == nullptr);   // success is not a failure to borrow for
}

TEST_CASE("oom fallback A4-B1: no variant yet means only the spare serves", "[oom-fallback]") {
    int a = 0;
    int b = 0;
    int* const spare = &b;
    int* const stale = &a; // what an empty variant list must never be read as
    // has_existing == false: the existing value is ignored even if non-null.
    CHECK(F::SelectFallbackSampler(F::ErrorTooManyObjects, false, stale, spare) == spare);
    CHECK(F::SelectFallbackSampler(F::ErrorTooManyObjects, false, stale, static_cast<int*>(nullptr)) == nullptr);
    CHECK(F::SelectFallbackSampler(F::ErrorTooManyObjects, false, static_cast<int*>(nullptr), static_cast<int*>(nullptr)) ==
          nullptr);
    // A variant that exists but is null falls to the spare; no spare either: rethrow.
    CHECK(F::SelectFallbackSampler(F::ErrorOutOfHostMemory, true, static_cast<int*>(nullptr), spare) == spare);
    CHECK(F::SelectFallbackSampler(F::ErrorOutOfHostMemory, true, static_cast<int*>(nullptr), static_cast<int*>(nullptr)) ==
          nullptr);
    // The first variant wins over the spare.
    CHECK(F::SelectFallbackSampler(F::ErrorOutOfHostMemory, true, stale, spare) == stale);
    // An ineligible result never borrows, with or without a spare.
    CHECK(F::SelectFallbackSampler(-4, false, stale, spare) == nullptr);
}
