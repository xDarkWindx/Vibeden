// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/status_bar_gate.h"

#include <utility>

#include <QAction>
#include <QCoreApplication>
#include <QWidget>

#include "common/logging.h"

namespace DesktopTheme {

StatusBarGate::StatusBarGate(QAction* toggle_, QWidget* status_bar_, std::function<bool()> may_show_)
    : toggle(toggle_), status_bar(status_bar_), may_show(std::move(may_show_)) {}

void StatusBarGate::SetThemeAllows(bool allows) {
    if (!toggle || !status_bar || allows != hidden_by_theme) {
        return; // nothing changes (the same state as before, or the window is going)
    }
    if (!allows) {
        player_choice = toggle->isChecked();
        hidden_by_theme = true;
        toggle->setChecked(false);
        toggle->setEnabled(false);
        toggle->setToolTip(QCoreApplication::translate(
            "DesktopTheme", "The current interface theme shows its own status bar"));
        status_bar->hide();
        LOG_INFO(Frontend, "Theme hides the window's status bar (nativeStatusBar false); the player's "
                           "setting stays {}",
                 player_choice ? "shown" : "hidden");
        return;
    }
    hidden_by_theme = false;
    toggle->setEnabled(true);
    toggle->setToolTip({});
    toggle->setChecked(player_choice);
    status_bar->setVisible(player_choice && (!may_show || may_show()));
    LOG_INFO(Frontend, "Theme gives the window's status bar back ({})", player_choice ? "shown" : "hidden");
}

void StatusBarGate::SetPlayerChoice(bool shown) {
    player_choice = shown;
    if (hidden_by_theme || !toggle || !status_bar) {
        return;
    }
    toggle->setChecked(shown);
    status_bar->setVisible(shown && (!may_show || may_show()));
}

bool StatusBarGate::PlayerChoice() const {
    return hidden_by_theme || !toggle ? player_choice : toggle->isChecked();
}

} // namespace DesktopTheme
