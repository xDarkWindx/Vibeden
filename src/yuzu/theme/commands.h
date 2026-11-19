// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <QObject>

class QAction;

namespace DesktopTheme {

// The closed list of command IDs the theme format names (the reader accepts exactly these).
inline constexpr std::array<std::string_view, 8> CommandIds{
    "open-file", "add-directory", "settings", "play",
    "properties", "filter-favorites", "sort-title", "sort-playtime",
};

[[nodiscard]] bool IsCommandId(std::string_view id);

// Maps a command ID to one QAction owned elsewhere (the window or the game list). Each ID is bound once
// when the window is built; layouts only ever see the same instance, so a shortcut, a button and a menu
// item trigger the same slot. An ID without an operation resolves to a disabled placeholder that the
// registry owns, and is reported by Unbound() so each package can log it once.
class CommandRegistry : public QObject {
    Q_OBJECT

public:
    explicit CommandRegistry(QObject* parent = nullptr);

    // Returns false (and logs) for an unknown ID or a second binding of the same ID.
    bool Bind(std::string_view id, QAction* action);

    // The bound action, or the disabled placeholder. Null only for an ID outside CommandIds.
    [[nodiscard]] QAction* Resolve(std::string_view id);
    [[nodiscard]] bool IsBound(std::string_view id) const;

private:
    std::map<std::string, QAction*, std::less<>> bound;
    std::map<std::string, QAction*, std::less<>> placeholders;
};

} // namespace DesktopTheme
