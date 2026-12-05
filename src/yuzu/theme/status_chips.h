// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <string_view>

namespace DesktopTheme {

// Public, stable IDs of the status bar indicators a theme may color (style.statusChips). The window
// tags each indicator with the ID in the dynamic property below; the generated QSS selects on it, so
// the existing object names and their style files keep working.
inline constexpr std::array<std::string_view, 6> StatusChipIds{
    "renderer", "gpu-accuracy", "dock-mode", "filter", "aa", "volume",
};
inline constexpr const char* StatusChipProperty = "statusChip";

} // namespace DesktopTheme
