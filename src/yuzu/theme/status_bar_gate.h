// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QPointer>

class QAction;
class QWidget;

namespace DesktopTheme {

// The window's own status bar under an interface that brings its own (8.6 item 4, `nativeStatusBar:
// false`): while such a layer is applied the bar is hidden and "Show Status Bar" shows unchecked and
// disabled, with a tip; the player's choice is kept apart, saved as it was and given back when a
// theme without that key is applied.
class StatusBarGate {
public:
    // `may_show` says whether the window shows the bar at all now (not in fullscreen).
    StatusBarGate(QAction* toggle, QWidget* status_bar, std::function<bool()> may_show);

    // After each swap: false while the applied interface hides the window's bar.
    void SetThemeAllows(bool allows);
    // The player's choice read from the settings (startup): applied now unless a theme hides the bar.
    void SetPlayerChoice(bool shown);
    // What to save: the player's choice, never the theme's.
    [[nodiscard]] bool PlayerChoice() const;
    [[nodiscard]] bool HiddenByTheme() const {
        return hidden_by_theme;
    }

private:
    QPointer<QAction> toggle;
    QPointer<QWidget> status_bar;
    std::function<bool()> may_show;
    bool hidden_by_theme = false;
    bool player_choice = true;
};

} // namespace DesktopTheme
