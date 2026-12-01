// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <string_view>

// The closed list of emulator settings a theme may show (8.20 item 1). No Qt: the manifest reader
// checks a `setting` leaf's key against it, and the registry (setting_registry.h) refuses an entry
// that is not on it, so a new public setting is one row here plus its binding in the window.
namespace DesktopTheme {

enum class SettingType {
    Enum,  // a closed set of options: a combo on a leaf, a submenu with the value checked in a menu
    Range, // an integer from a minimum to a maximum: a slider with its value
};

struct SettingId {
    std::string_view id;
    SettingType type;
};

inline constexpr std::array<SettingId, 3> SettingIds{{
    {"video.antialiasing", SettingType::Enum},
    {"audio.volume", SettingType::Range},
    {"video.vsync", SettingType::Enum}, // the modes the active device offers (8.22)
}};

[[nodiscard]] inline const SettingId* FindSettingId(std::string_view id) {
    const auto it = std::ranges::find(SettingIds, id, &SettingId::id);
    return it == SettingIds.end() ? nullptr : &*it;
}

} // namespace DesktopTheme
