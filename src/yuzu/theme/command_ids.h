// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

// The closed list of command IDs the theme format names. No Qt: the manifest reader and the
// registry (commands.h) read the same table, so a new reader command needs a registry entry.
namespace DesktopTheme {

inline constexpr std::array<std::string_view, 15> CommandIds{
    "open-file", "add-directory", "settings", "play", "properties", "filter-favorites", "sort-title",
    "sort-playtime",
    // Emulation commands (8.4 item 1), bound to the window's own actions.
    "fullscreen", "restart", "stop", "pause-toggle", "speed-toggle", "screenshot", "mute-toggle",
};

[[nodiscard]] inline bool IsCommandId(std::string_view id) {
    return std::ranges::find(CommandIds, id) != CommandIds.end();
}

// `panel-toggle:<id>` collapses and shows the `panel` node <id> of the UI layout (8.4 item 2). The
// panel ID, or nothing when `id` is not of that form or names an invalid layout ID.
inline constexpr std::string_view PanelTogglePrefix = "panel-toggle:";
[[nodiscard]] inline std::optional<std::string_view> PanelToggleTarget(std::string_view id) {
    if (!id.starts_with(PanelTogglePrefix)) {
        return std::nullopt;
    }
    const auto panel = id.substr(PanelTogglePrefix.size());
    const bool valid = !panel.empty() && std::ranges::all_of(panel, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
    return valid ? std::optional{panel} : std::nullopt;
}

// What an `actions` item may name: a fixed command or a panel toggle.
[[nodiscard]] inline bool IsLayoutCommand(std::string_view id) {
    return IsCommandId(id) || PanelToggleTarget(id).has_value();
}

} // namespace DesktopTheme
