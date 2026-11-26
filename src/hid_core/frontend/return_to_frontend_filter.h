// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <mutex>

#include "common/common_types.h"
#include "hid_core/hid_types.h"

namespace Core::HID {

// Synchronous per-device filter before NPad reads EmulatedController buttons (3d-B1).
// Suppresses the configured "Return to Frontend" chord for the game, locks game delivery on that
// device while the frontend menu is open, and only reopens after all held chord buttons release.
class ReturnToFrontendFilter {
public:
    using TriggerCallback = std::function<void(u64 session_gen)>;

    struct Sequence {
        NpadButton npad{NpadButton::None};
        u64 home{0};
        u64 capture{0};

        [[nodiscard]] bool Empty() const {
            return npad == NpadButton::None && home == 0 && capture == 0;
        }
    };

    void Configure(Sequence seq, u64 session_generation, TriggerCallback on_trigger) {
        std::scoped_lock lock{mutex};
        sequence = seq;
        session_gen = session_generation;
        callback = std::move(on_trigger);
        locked = false;
        reopen_on_release = false;
        held_npad = NpadButton::None;
        held_home = 0;
        held_capture = 0;
    }

    void SetSessionGeneration(u64 session_generation) {
        std::scoped_lock lock{mutex};
        session_gen = session_generation;
        locked = false;
        reopen_on_release = false;
        held_npad = NpadButton::None;
        held_home = 0;
        held_capture = 0;
    }

    void OnDisconnected() {
        std::scoped_lock lock{mutex};
        locked = false;
        reopen_on_release = false;
        held_npad = NpadButton::None;
        held_home = 0;
        held_capture = 0;
    }

    void ArmReleaseGuard() {
        std::scoped_lock lock{mutex};
        if (locked) {
            reopen_on_release = true;
        }
    }

    [[nodiscard]] bool IsLocked() const {
        std::scoped_lock lock{mutex};
        return locked;
    }

    // Processes raw device buttons synchronously before delivery to NPad.
    // Returns the button mask visible to the game.
    NpadButtonState FilterNpad(NpadButton npad_raw, u64 home_raw, u64 capture_raw, bool connected) {
        TriggerCallback fire;
        u64 fire_gen = 0;
        NpadButtonState result{npad_raw};
        {
            std::scoped_lock lock{mutex};
            if (!connected) {
                locked = false;
                reopen_on_release = false;
                held_npad = NpadButton::None;
                held_home = 0;
                held_capture = 0;
                return {NpadButton::None};
            }
            if (locked) {
                const bool held_still_down =
                    (npad_raw & held_npad) != NpadButton::None ||
                    (home_raw & held_home) != 0 ||
                    (capture_raw & held_capture) != 0;
                if (reopen_on_release && !held_still_down) {
                    locked = false;
                    reopen_on_release = false;
                    held_npad = NpadButton::None;
                    held_home = 0;
                    held_capture = 0;
                    return {npad_raw};
                }
                return {NpadButton::None};
            }
            if (!sequence.Empty()) {
                const bool chord_complete =
                    (npad_raw & sequence.npad) == sequence.npad &&
                    (home_raw & sequence.home) == sequence.home &&
                    (capture_raw & sequence.capture) == sequence.capture;
                if (chord_complete) {
                    locked = true;
                    reopen_on_release = false;
                    held_npad = sequence.npad;
                    held_home = sequence.home;
                    held_capture = sequence.capture;
                    fire = callback;
                    fire_gen = session_gen;
                    result = {NpadButton::None};
                }
            }
        }
        if (fire) {
            fire(fire_gen);
        }
        return result;
    }

private:
    mutable std::mutex mutex;
    Sequence sequence{};
    u64 session_gen{0};
    TriggerCallback callback;
    bool locked{false};
    bool reopen_on_release{false};
    NpadButton held_npad{NpadButton::None};
    u64 held_home{0};
    u64 held_capture{0};
};

} // namespace Core::HID
