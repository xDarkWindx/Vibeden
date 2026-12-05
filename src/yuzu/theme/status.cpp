// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/status.h"

#include <algorithm>

namespace DesktopTheme {

std::string_view StatusFieldName(StatusField field) {
    return std::ranges::find(StatusFieldNames, field, &std::pair<StatusField, std::string_view>::first)
        ->second;
}

std::optional<StatusField> StatusFieldFromName(std::string_view name) {
    const auto it =
        std::ranges::find(StatusFieldNames, name, &std::pair<StatusField, std::string_view>::second);
    if (it == StatusFieldNames.end()) {
        return std::nullopt;
    }
    return it->first;
}

std::string_view ShaderStateName(ShaderState state) {
    return std::ranges::find(ShaderStateNames, state, &std::pair<ShaderState, std::string_view>::first)
        ->second;
}

std::optional<ShaderState> ShaderStateFromName(std::string_view name) {
    const auto it =
        std::ranges::find(ShaderStateNames, name, &std::pair<ShaderState, std::string_view>::second);
    if (it == ShaderStateNames.end()) {
        return std::nullopt;
    }
    return it->first;
}

ShaderState ClassifyShaderState(std::uint64_t stalls, int building, bool cache_window) {
    if (stalls > 0) {
        return ShaderState::Stall;
    }
    if (building > 0) {
        return ShaderState::Compiling;
    }
    return cache_window ? ShaderState::Cache : ShaderState::Idle;
}

bool InCacheWindow(bool loading, std::optional<std::uint64_t> finished_ns, std::uint64_t now_ns,
                   std::uint64_t hold_ns) {
    if (loading) {
        return true;
    }
    return finished_ns && now_ns >= *finished_ns && now_ns - *finished_ns < hold_ns;
}

std::string ExpandCount(std::string_view text, std::uint64_t count) {
    static constexpr std::string_view Token = "{n}";
    std::string out;
    std::size_t begin = 0;
    while (true) {
        const auto at = text.find(Token, begin);
        out += text.substr(begin, at == std::string_view::npos ? at : at - begin);
        if (at == std::string_view::npos) {
            return out;
        }
        out += std::to_string(count);
        begin = at + Token.size();
    }
}

BatteryIndicator MakeBatteryIndicator(bool keyboard, BatteryLevel level) {
    if (keyboard) {
        return {BatteryIndicator::Kind::Keyboard, 0, false};
    }
    switch (level) {
    case BatteryLevel::None:
        // Wired, or a controller that does not report: no bars rather than a full battery.
        break;
    case BatteryLevel::Empty:
        return {BatteryIndicator::Kind::Bars, 0, false};
    case BatteryLevel::Critical:
        return {BatteryIndicator::Kind::Bars, 1, false};
    case BatteryLevel::Low:
        return {BatteryIndicator::Kind::Bars, 2, false};
    case BatteryLevel::Medium:
        return {BatteryIndicator::Kind::Bars, 3, false};
    case BatteryLevel::Full:
        return {BatteryIndicator::Kind::Bars, BatteryBars, false};
    case BatteryLevel::Charging:
        return {BatteryIndicator::Kind::Bars, BatteryBars, true};
    }
    return {};
}

} // namespace DesktopTheme
