// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <array>
#include <span>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "video_core/download_staging.h"

TEST_CASE("download staging waits then invalidates before CPU read", "[download]") {
    struct Ref { std::span<int> mapped_span; };
    struct Runtime {
        std::string trace;
        void InvalidateStaging(const Ref& ref) {
            REQUIRE(trace == "wait ");
            trace += "invalidate ";
            ref.mapped_span[0] = 42; // CPU cache becomes visible only here.
        }
    } runtime;
    std::array data{0};
    Ref ref{data};
    auto span = VideoCommon::ReadDownload(runtime, ref, [&] { runtime.trace += "wait "; });
    REQUIRE(span[0] == 42);
    runtime.trace += "read";
    REQUIRE(runtime.trace == "wait invalidate read");
}

TEST_CASE("download staging async pop uses completed fence", "[download]") {
    struct Ref { std::span<int> mapped_span; };
    struct Runtime {
        bool fence_complete{};
        bool invalidated{};
        void InvalidateStaging(const Ref&) {
            REQUIRE(fence_complete);
            invalidated = true;
        }
    } runtime;
    std::array data{7};
    runtime.fence_complete = true; // The external fence manager owns this wait.
    const auto span = VideoCommon::ReadDownload(runtime, Ref{data}, [] {});
    REQUIRE(runtime.invalidated);
    REQUIRE(span[0] == 7);
}
