// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/game_surface.h"

#include <QBoxLayout>
#include <QLayout>

#include "common/logging.h"

namespace DesktopTheme {

SurfacePlan PlanGameSurface(const SurfaceState& state) {
    if (!state.single_window) {
        // The game has its own window; the composition is the main window's whole content.
        // Showing it when the window mode changes stays the owner's, as before the themes.
        return {GameHome::Detached, GameHome::MainLayout, CompositionAction::Keep};
    }
    if (!state.running) {
        // Parked hidden in the main layout until the next game, as before the themes.
        return {GameHome::MainLayout, GameHome::MainLayout, CompositionAction::Keep};
    }
    if (state.has_slot && !state.fullscreen) {
        return {GameHome::Slot, GameHome::Slot, CompositionAction::Show};
    }
    // No slot, or fullscreen: only the game.
    return {GameHome::MainLayout, GameHome::MainLayout, CompositionAction::Hide};
}

GameSurfaceHost::GameSurfaceHost(QWidget& game_, QBoxLayout& main_layout_,
                                 std::vector<QWidget*> companion_widgets)
    : game(game_), main_layout(main_layout_) {
    for (auto* widget : companion_widgets) {
        companions.emplace_back(widget);
    }
}

bool GameSurfaceHost::MoveTo(QWidget& widget, GameHome where, QWidget* slot, bool keep_shown) {
    QWidget* parent = widget.parentWidget();
    switch (where) {
    case GameHome::Detached:
        if (parent == nullptr) {
            return false;
        }
        break;
    case GameHome::Slot:
        if (parent == slot && slot->layout()->indexOf(&widget) >= 0) {
            return false;
        }
        break;
    case GameHome::MainLayout:
        if (main_layout.indexOf(&widget) >= 0) {
            return false;
        }
        break;
    }
    const bool shown = !widget.isHidden();
    main_layout.removeWidget(&widget);
    if (parent != nullptr && parent->layout() != nullptr) {
        parent->layout()->removeWidget(&widget); // a slot's own layout
    }
    switch (where) {
    case GameHome::Detached:
        widget.setParent(nullptr);
        break;
    case GameHome::Slot:
        slot->layout()->addWidget(&widget);
        break;
    case GameHome::MainLayout:
        main_layout.addWidget(&widget);
        break;
    }
    // Reparenting hides a widget; one inside the window comes back as it was.
    if (keep_shown && where != GameHome::Detached) {
        widget.setVisible(shown);
    }
    return true;
}

int GameSurfaceHost::Apply(const SurfacePlan& plan, QWidget* slot, QWidget* composition) {
    SurfacePlan effective = plan;
    if (plan.game == GameHome::Slot && (slot == nullptr || slot->layout() == nullptr)) {
        LOG_ERROR(Frontend, "Game surface: the composition has no usable game slot; the game takes "
                            "the whole window");
        effective = {GameHome::MainLayout, GameHome::MainLayout, CompositionAction::Hide};
    } else if (plan.game == GameHome::Slot &&
               !slot->isVisibleTo(composition != nullptr ? composition : slot->window())) {
        // The manifest reader refuses a hidden slot; this catches one that got through (a layout
        // built some other way) instead of showing a game nobody can see. Reported once per hidden spell.
        if (reported_hidden_slot != slot) {
            LOG_ERROR(Frontend, "Game surface: the game slot is hidden while the game runs (the slot or an "
                                "ancestor has visible false or visibleWhen idle); the game takes the whole "
                                "window");
            reported_hidden_slot = slot;
        }
        effective = {GameHome::MainLayout, GameHome::MainLayout, CompositionAction::Hide};
    } else {
        reported_hidden_slot = nullptr; // shown again: a later failure is reported again
    }
    if (effective.game != GameHome::Slot) {
        slot = nullptr;
    }
    if (composition != nullptr && effective.composition == CompositionAction::Hide) {
        composition->hide();
    }
    int moved = 0;
    const bool game_moved = MoveTo(game, effective.game, slot, true);
    moved += game_moved ? 1 : 0;
    const GameHome companion_home =
        effective.companions == GameHome::Slot && slot != nullptr ? GameHome::Slot : GameHome::MainLayout;
    for (const auto& companion : companions) {
        if (companion && MoveTo(*companion, companion_home, slot, true)) {
            ++moved;
        }
    }
    if (composition != nullptr && effective.composition == CompositionAction::Show) {
        composition->show();
    }
    if (effective.game == GameHome::Slot) {
        used_slot = true;
        if (game_moved && game.isVisible()) {
            game.setFocus(); // the game takes the controls when it lands in the slot
        }
    }
    home = effective.game;
    current_slot = slot;
    moves += moved;
    return moved;
}

void GameSurfaceHost::RememberTrigger(QWidget* focus) {
    trigger = focus;
    used_slot = false;
}

bool GameSurfaceHost::RestoreTrigger() {
    const bool back = used_slot && trigger && trigger->isVisible() && trigger->isEnabled();
    if (back) {
        trigger->setFocus();
    }
    trigger = nullptr;
    used_slot = false;
    return back;
}

bool PlaceOverlay(QWidget& widget, QWidget* slot, QWidget& owner, Qt::WindowFlags floating_flags) {
    QWidget* parent = widget.parentWidget();
    if (slot != nullptr) {
        if (slot->layout() == nullptr) {
            LOG_ERROR(Frontend, "Overlay slot has no layout; the overlay stays floating");
            return false;
        }
        if (parent == slot && !widget.isWindow()) {
            return false;
        }
    } else if (parent == &owner && widget.isWindow()) {
        return false;
    }
    const bool shown = !widget.isHidden();
    if (parent != nullptr && parent->layout() != nullptr) {
        parent->layout()->removeWidget(&widget);
    }
    if (slot != nullptr) {
        widget.setParent(slot, Qt::Widget);
        widget.setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        widget.setMinimumSize(0, 0);
        slot->layout()->addWidget(&widget);
    } else {
        widget.setParent(&owner, floating_flags);
        widget.setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    }
    widget.setVisible(shown);
    return true;
}

} // namespace DesktopTheme
