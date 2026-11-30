// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <vector>

#include <QPointer>
#include <QWidget>

class QBoxLayout;

namespace DesktopTheme {

// Where the game's render widget lives (desenho-tecnico-ui-temas.md 6b).
enum class GameHome {
    Detached,   // its own top-level window (separate-window mode)
    MainLayout, // the window's main layout, with the composition hidden while a game runs
    Slot,       // the gameSurface of the active composition, which stays visible
};
enum class CompositionAction { Keep, Hide, Show };

struct SurfaceState {
    bool single_window = true;
    bool running = false;
    bool fullscreen = false;
    // The active UI layout has a gameSurface.
    bool has_slot = false;
    bool operator==(const SurfaceState&) const = default;
};

struct SurfacePlan {
    GameHome game = GameHome::MainLayout;
    // The loading screen goes where the game goes, but never into a window of its own.
    GameHome companions = GameHome::MainLayout;
    // What the composition does for the game; Keep leaves it to the library (placeholder or list).
    CompositionAction composition = CompositionAction::Keep;
    bool operator==(const SurfacePlan&) const = default;
};

// The decision alone. Without a slot it is what the window always did: the game takes the main layout
// and the composition hides while it runs; fullscreen shows only the game.
[[nodiscard]] SurfacePlan PlanGameSurface(const SurfaceState& state);

// Carries a plan out on real widgets. The owner keeps owning every widget; this only moves them
// between the main layout, the slot and a top-level window, keeping whether each was shown (except a
// detached game, which the owner shows as before). Applying the same plan to the same slot again
// moves nothing.
class GameSurfaceHost {
public:
    GameSurfaceHost(QWidget& game, QBoxLayout& main_layout, std::vector<QWidget*> companions = {});

    // Returns how many widgets moved. `slot` must be set when the plan says Slot and shown within
    // `composition` (else the game goes to the main layout with the composition hidden, logged);
    // `composition` may be null (no theme).
    int Apply(const SurfacePlan& plan, QWidget* slot, QWidget* composition);

    [[nodiscard]] std::optional<GameHome> Home() const {
        return home;
    }
    [[nodiscard]] int Moves() const {
        return moves;
    }

    // The widget that had the focus when the game was asked for (a play button, the collection).
    // It gets the focus back when a session that used the slot ends; otherwise nothing changes.
    void RememberTrigger(QWidget* focus);
    // True when the focus went back; forgets the trigger and the session either way.
    bool RestoreTrigger();

private:
    bool MoveTo(QWidget& widget, GameHome where, QWidget* slot, bool keep_shown);

    QWidget& game;
    QBoxLayout& main_layout;
    std::vector<QPointer<QWidget>> companions;
    std::optional<GameHome> home;
    QPointer<QWidget> current_slot;
    QPointer<QWidget> trigger;
    QPointer<QWidget> reported_hidden_slot; // the slot already logged as hidden
    bool used_slot = false;
    int moves = 0;
};

// The embedded overlay (6b item 4): moves `widget` into `slot` as a plain child, or, with no slot, back
// to a top-level window owned by `owner` with `floating_flags`; keeps whether it was shown. Returns
// true when it moved.
bool PlaceOverlay(QWidget& widget, QWidget* slot, QWidget& owner, Qt::WindowFlags floating_flags);

} // namespace DesktopTheme
