// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The FrameStats window option from the configuration file to the session's window (docs/ocarina-walk-design.md 21 and
// 26, Walk-B6): the real Settings::Values member is loaded from text as the configuration loader does (LoadString) and
// its value goes to FrameStats::ChooseWindow, as Recorder::Begin does. A value outside 1 to 30 must reach the choice
// raw, so that it is reported and replaced by the 4 s default, never clamped in silence by the setting.

#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "common/settings.h"
#include "video_core/frame_stats.h"

using VideoCommon::FrameStats::ChooseWindow;

TEST_CASE("The FrameStats window option reaches the session raw: 0 and 31 are errors and 4 s", "[frame_stats_setting]") {
    const auto values = std::make_unique<Settings::Values>();
    auto& option = values->frame_stats_window_s;
    CHECK(option.GetValue() == 4);
    CHECK(ChooseWindow(option.GetValue()).window_us == 4'000'000);
    for (const auto& [text, raw] : {std::pair{"0", 0U}, std::pair{"31", 31U}}) {
        INFO("loaded " << text);
        option.LoadString(text);
        CHECK(option.GetValue() == raw);
        const auto choice = ChooseWindow(option.GetValue());
        CHECK_FALSE(choice.in_range);
        CHECK(choice.window_us == 4'000'000);
    }
    option.LoadString("7");
    CHECK(ChooseWindow(option.GetValue()).in_range);
    CHECK(ChooseWindow(option.GetValue()).window_us == 7'000'000);
    option.LoadString("30");
    CHECK(ChooseWindow(option.GetValue()).window_us == 30'000'000);
}
