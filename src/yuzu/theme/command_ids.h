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

inline constexpr auto CommandIds = std::to_array<std::string_view>({
    "open-file", "add-directory", "settings", "play", "properties", "filter-favorites", "sort-title",
    "sort-playtime",
    // Emulation commands (8.4 item 1), bound to the window's own actions.
    "fullscreen", "restart", "stop", "pause-toggle", "speed-toggle", "screenshot", "mute-toggle",
    "toggle-menu-bar",
    // A frameless window's own buttons (`nativeFrame: false`); maximize is checked while maximized.
    "window-minimize", "window-maximize", "window-close",
    // The library: the selected game's context menu, the flat order (sort-default is the scan order)
    // and the platform filter; each group is checkable and exclusive.
    "game-menu", "sort-default", "platform-all", "platform-switch2", "platform-switch1",
    // The card size of the grid and carousel, relative to the layout's (75%, 100%, 125%).
    "card-size-small", "card-size-medium", "card-size-large",
    // The window's own menus, as a submenu or a menu button.
    "menu-file", "menu-emulation", "menu-view", "menu-tools", "menu-multiplayer", "menu-help",
});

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

// `library-variant:<name>` makes <name> the active variant of the library layer, the choice the
// player's own menus make (8.8 item 2). The variant name, or nothing when `id` is not of that form or
// names an invalid ID; the reader checks that the layer has the variant.
inline constexpr std::string_view LibraryVariantPrefix = "library-variant:";
[[nodiscard]] inline std::optional<std::string_view> LibraryVariantTarget(std::string_view id) {
    if (!id.starts_with(LibraryVariantPrefix)) {
        return std::nullopt;
    }
    const auto variant = id.substr(LibraryVariantPrefix.size());
    const bool valid = !variant.empty() && std::ranges::all_of(variant, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
    return valid ? std::optional{variant} : std::nullopt;
}

// `settings-menu:<id>` opens a menu with the `setting` leaves of the `panel` node <id>, in declared
// order (8.20 item 4). The panel ID, or nothing when `id` is not of that form or names an invalid
// layout ID; the reader checks that the layout has that panel and that it holds a setting leaf.
inline constexpr std::string_view SettingsMenuPrefix = "settings-menu:";
[[nodiscard]] inline std::optional<std::string_view> SettingsMenuTarget(std::string_view id) {
    if (!id.starts_with(SettingsMenuPrefix)) {
        return std::nullopt;
    }
    const auto panel = id.substr(SettingsMenuPrefix.size());
    const bool valid = !panel.empty() && std::ranges::all_of(panel, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
    return valid ? std::optional{panel} : std::nullopt;
}

// What an `actions` item may name: a fixed command, a panel toggle, a library variant or a settings
// menu.
[[nodiscard]] inline bool IsLayoutCommand(std::string_view id) {
    return IsCommandId(id) || PanelToggleTarget(id).has_value() || LibraryVariantTarget(id).has_value() ||
           SettingsMenuTarget(id).has_value();
}

} // namespace DesktopTheme
