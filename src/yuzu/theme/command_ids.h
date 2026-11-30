// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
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

} // namespace DesktopTheme
