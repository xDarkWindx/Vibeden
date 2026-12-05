// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"

namespace DesktopTheme {

enum class FrontendReturnState {
    Idle,
    InGame,
    InFrontendMenu,
    Stopping,
};

// Pure state machine for returning to the frontend menu during gameplay (3d-B2).
class FrontendReturnMachine {
public:
    struct LeaveResult {
        bool transitioned{false};
        bool restore_fullscreen{false};
        bool should_resume{false};
    };

    [[nodiscard]] FrontendReturnState State() const {
        return state;
    }

    [[nodiscard]] u64 SessionGen() const {
        return session_gen;
    }

    [[nodiscard]] bool PausedByReturn() const {
        return paused_by_return;
    }

    [[nodiscard]] bool WasFullscreen() const {
        return was_fullscreen;
    }

    [[nodiscard]] bool SingleWindow() const {
        return single_window;
    }

    void BeginSession() {
        state = FrontendReturnState::InGame;
        paused_by_return = false;
        was_fullscreen = false;
        single_window = false;
    }

    bool TryEnterMenu(u64 event_gen, bool emu_running, bool is_fullscreen, bool is_single_window) {
        if (state != FrontendReturnState::InGame || event_gen != session_gen) {
            return false;
        }
        state = FrontendReturnState::InFrontendMenu;
        paused_by_return = emu_running;
        was_fullscreen = is_fullscreen;
        single_window = is_single_window;
        return true;
    }

    LeaveResult LeaveMenu(bool resume) {
        if (state != FrontendReturnState::InFrontendMenu) {
            return {};
        }
        const LeaveResult result{
            .transitioned = true,
            .restore_fullscreen = was_fullscreen,
            .should_resume = resume && paused_by_return,
        };
        state = FrontendReturnState::InGame;
        paused_by_return = false;
        was_fullscreen = false;
        single_window = false;
        return result;
    }

    void BeginStopping() {
        if (state == FrontendReturnState::InGame ||
            state == FrontendReturnState::InFrontendMenu) {
            state = FrontendReturnState::Stopping;
            paused_by_return = false;
            was_fullscreen = false;
            single_window = false;
        }
    }

    [[nodiscard]] bool ShouldAutoPause(bool emu_running) const {
        return emu_running && state == FrontendReturnState::InGame;
    }

    [[nodiscard]] bool ShouldAutoResume(bool emu_running, bool auto_paused) const {
        return !emu_running && auto_paused && state == FrontendReturnState::InGame;
    }

    [[nodiscard]] bool AllowsPauseToggle() const {
        return state == FrontendReturnState::InGame;
    }

    void EndSession() {
        state = FrontendReturnState::Idle;
        paused_by_return = false;
        was_fullscreen = false;
        single_window = false;
        ++session_gen;
    }

private:
    FrontendReturnState state{FrontendReturnState::Idle};
    bool paused_by_return{false};
    bool was_fullscreen{false};
    bool single_window{false};
    u64 session_gen{1};
};

} // namespace DesktopTheme
