// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <array>
#include <utility>
#include <catch2/catch_test_macros.hpp>
#include "video_core/work_outcomes.h"
using namespace VideoCommon::WorkOutcomes;

TEST_CASE("work outcomes classify every existing exit into a distinct bucket", "[work-outcomes]") {
    constexpr std::array expected{
        std::pair{Event::DrawRecorded, Bucket::DrawRecorded},
        std::pair{Event::DrawTranslating, Bucket::DrawTranslating},
        std::pair{Event::DrawNotBuilt, Bucket::DrawNotBuilt},
        std::pair{Event::DrawReplaced, Bucket::DrawReplaced},
        std::pair{Event::DrawNoPipeline, Bucket::DrawNoPipeline},
        std::pair{Event::DrawConfigure, Bucket::DrawConfigure},
        std::pair{Event::DrawException, Bucket::DrawException},
        std::pair{Event::DispatchRecorded, Bucket::DispatchRecorded},
        std::pair{Event::DispatchNoPipeline, Bucket::DispatchNoPipeline},
        std::pair{Event::DispatchConfigure, Bucket::DispatchConfigure},
        std::pair{Event::DispatchGridLimit, Bucket::DispatchGridLimit},
        std::pair{Event::DispatchException, Bucket::DispatchException},
    };
    Counters counts{};
    for (const auto& [event, bucket] : expected) {
        CHECK(Classify(event) == bucket);
        ++counts[static_cast<std::size_t>(Classify(event))];
    }
    for (const auto value : counts) CHECK(value == 1);
}

TEST_CASE("work outcomes report labels and rates without merging skips and rejections", "[work-outcomes]") {
    Counters counts{};
    for (std::size_t i = 0; i < counts.size(); ++i) counts[i] = (i + 1) * 4;
    CHECK(Report(counts, 4.0) ==
        "Work outcomes: draws recorded 1/s, skipped (async build: translating 2/s, not built 3/s), "
        "replaced 4/s, rejected (no pipeline 5/s, configure 6/s, exception 7/s); dispatches recorded "
        "8/s, rejected (no pipeline 9/s, configure 10/s, grid limit 11/s, exception 12/s)");
    CHECK(Report(Counters{}, 4.0) ==
        "Work outcomes: draws recorded 0/s, skipped (async build: translating 0/s, not built 0/s), "
        "replaced 0/s, rejected (no pipeline 0/s, configure 0/s, exception 0/s); dispatches recorded "
        "0/s, rejected (no pipeline 0/s, configure 0/s, grid limit 0/s, exception 0/s)");
}
