// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <QObject>

#include "yuzu/theme/command_ids.h"

class QAction;

namespace DesktopTheme {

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

    // The bound action, or the disabled placeholder; for `panel-toggle:<id>`, one action per panel
    // that the registry owns and that emits PanelToggleRequested, and for `library-variant:<name>` one
    // per variant that emits LibraryVariantRequested. Null for any other ID.
    [[nodiscard]] QAction* Resolve(std::string_view id);
    // True for a bound ID and for every valid panel toggle or library variant (their operation is
    // the signal below).
    [[nodiscard]] bool IsBound(std::string_view id) const;

signals:
    // A `panel-toggle:<id>` action ran (a button, a menu item or a panel's own "_").
    void PanelToggleRequested(const QString& panel);
    // A `library-variant:<name>` action ran.
    void LibraryVariantRequested(const QString& variant);

private:
    std::map<std::string, QAction*, std::less<>> bound;
    std::map<std::string, QAction*, std::less<>> placeholders;
    std::map<std::string, QAction*, std::less<>> panel_toggles;
    std::map<std::string, QAction*, std::less<>> library_variants;
};

} // namespace DesktopTheme
