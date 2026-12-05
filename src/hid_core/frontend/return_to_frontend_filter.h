// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>
#include <mutex>

#include "common/common_types.h"
#include "hid_core/hid_types.h"

namespace Core::HID {

// Synchronous per-device filter before NPad and ButtonPoller read EmulatedController buttons (3d-B1).
// Publishes one coherent filtered snapshot per state update under a single mutex, rejects stale or
// duplicate sequence numbers, separates turbo duty-cycle masking from physical button release, and
// holds all buttons still pressed when leaving the frontend menu until released.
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

    struct FilteredButtons {
        NpadButtonState npad{NpadButton::None};
        HomeButtonState home{};
        CaptureButtonState capture{};
    };

    struct ButtonSnapshot {
        u64 sample_seq{0};
        u64 captured_arm_epoch{0};
        bool has_arm_epoch{false};
        NpadButton npad{NpadButton::None};
        u64 home{0};
        u64 capture{0};
        bool connected{false};
    };

    [[nodiscard]] u64 ArmEpoch() const {
        std::scoped_lock lock{mutex};
        return armed ? arm_epoch : 0;
    }

    void Configure(Sequence seq, u64 session_generation, TriggerCallback on_trigger) {
        std::scoped_lock lock{mutex};
        const bool same_session = (session_gen == session_generation);
        const bool was_armed = armed;
        armed = true;
        sequence = seq;
        session_gen = session_generation;
        callback = std::move(on_trigger);
        if (!same_session || !was_armed) {
            ++arm_epoch;
        }
        if (!same_session) {
            ClearLockStateLocked();
            SyncUnarmedFilteredLocked();
        }
    }

    void ClearCallback() {
        std::scoped_lock lock{mutex};
        armed = false;
        callback = {};
        ClearLockStateLocked();
        SyncUnarmedFilteredLocked();
    }

    void SetSessionGeneration(u64 session_generation) {
        std::scoped_lock lock{mutex};
        armed = false;
        callback = {};
        session_gen = session_generation;
        ClearLockStateLocked();
        SyncUnarmedFilteredLocked();
    }

    void OnDisconnected() {
        std::scoped_lock lock{mutex};
        ClearLockStateLocked();
        last_npad_raw = NpadButton::None;
        last_home_raw = 0;
        last_capture_raw = 0;
        last_filtered = {};
    }

    void LockForMenu() {
        std::scoped_lock lock{mutex};
        locked = true;
        reopen_on_release = false;
        held_npad |= last_npad_raw;
        held_home |= last_home_raw;
        held_capture |= last_capture_raw;
        last_filtered = {};
    }

    void ArmReleaseGuard() {
        std::scoped_lock lock{mutex};
        held_npad |= last_npad_raw;
        held_home |= last_home_raw;
        held_capture |= last_capture_raw;
        if (locked || held_npad != NpadButton::None || held_home != 0 || held_capture != 0) {
            locked = true;
            reopen_on_release = true;
        }
    }

    [[nodiscard]] bool IsLocked() const {
        std::scoped_lock lock{mutex};
        return locked;
    }

    // Publishes a snapshot under a single mutex acquisition with a strictly monotonic version.
    FilteredButtons PublishSample(NpadButton npad_raw, u64 home_raw, u64 capture_raw,
                                  bool connected,
                                  NpadButton turbo_mask = static_cast<NpadButton>(~u64{0})) {
        TriggerCallback fire;
        u64 fire_gen = 0;
        FilteredButtons result{};
        {
            std::scoped_lock lock{mutex};
            const u64 seq = ++next_published_seq;
            result = FilterButtonsLocked(seq, npad_raw, home_raw, capture_raw, connected,
                                         turbo_mask, false, 0, fire, fire_gen);
        }
        if (fire) {
            fire(fire_gen);
        }
        return result;
    }

    // Reads the latest coherently published filtered snapshot (used by NPad and ButtonPoller).
    [[nodiscard]] FilteredButtons ReadFiltered(
        NpadButton turbo_mask = static_cast<NpadButton>(~u64{0})) const {
        std::scoped_lock lock{mutex};
        if (!armed) {
            FilteredButtons raw{};
            raw.npad.raw = last_npad_raw & turbo_mask;
            raw.home.raw = last_home_raw;
            raw.capture.raw = last_capture_raw;
            return raw;
        }
        FilteredButtons out = last_filtered;
        out.npad.raw = out.npad.raw & turbo_mask;
        return out;
    }

    // Processes raw physical device buttons synchronously.
    // `sample_seq` must be strictly increasing per device; stale or duplicate samples
    // (`sample_seq <= last_sample_seq`) are ignored.
    FilteredButtons FilterButtons(u64 sample_seq, NpadButton npad_raw, u64 home_raw,
                                  u64 capture_raw, bool connected,
                                  NpadButton turbo_mask = static_cast<NpadButton>(~u64{0}),
                                  bool has_arm_epoch = false, u64 captured_arm_epoch = 0) {
        TriggerCallback fire;
        u64 fire_gen = 0;
        FilteredButtons result{};
        {
            std::scoped_lock lock{mutex};
            result = FilterButtonsLocked(sample_seq, npad_raw, home_raw, capture_raw, connected,
                                         turbo_mask, has_arm_epoch, captured_arm_epoch, fire,
                                         fire_gen);
        }
        if (fire) {
            fire(fire_gen);
        }
        return result;
    }

    NpadButtonState FilterNpad(NpadButton npad_raw, u64 home_raw, u64 capture_raw, bool connected,
                               u64 sample_seq = 0,
                               NpadButton turbo_mask = static_cast<NpadButton>(~u64{0})) {
        return FilterButtons(sample_seq, npad_raw, home_raw, capture_raw, connected, turbo_mask)
            .npad;
    }

private:
    FilteredButtons FilterButtonsLocked(u64 sample_seq, NpadButton npad_raw, u64 home_raw,
                                        u64 capture_raw, bool connected, NpadButton turbo_mask,
                                        bool has_arm_epoch, u64 captured_arm_epoch,
                                        TriggerCallback& fire, u64& fire_gen) {
        if (sample_seq != 0 && sample_seq <= last_sample_seq) {
            FilteredButtons stale = last_filtered;
            stale.npad.raw = stale.npad.raw & turbo_mask;
            return stale;
        }
        if (sample_seq != 0) {
            last_sample_seq = sample_seq;
            if (sample_seq > next_published_seq) {
                next_published_seq = sample_seq;
            }
        }
        last_npad_raw = npad_raw;
        last_home_raw = home_raw;
        last_capture_raw = capture_raw;

        if (!connected) {
            ClearLockStateLocked();
            last_npad_raw = NpadButton::None;
            last_home_raw = 0;
            last_capture_raw = 0;
            last_filtered = {};
            return {};
        }

        if (!armed) {
            ClearLockStateLocked();
            FilteredButtons result{};
            result.npad.raw = npad_raw;
            result.home.raw = home_raw;
            result.capture.raw = capture_raw;
            last_filtered = result;
            result.npad.raw = result.npad.raw & turbo_mask;
            return result;
        }

        if (locked) {
            const bool held_still_down = (npad_raw & held_npad) != NpadButton::None ||
                                         (home_raw & held_home) != 0 ||
                                         (capture_raw & held_capture) != 0;
            if (reopen_on_release && !held_still_down) {
                ClearLockStateLocked();
                FilteredButtons result{};
                result.npad.raw = npad_raw;
                result.home.raw = home_raw;
                result.capture.raw = capture_raw;
                last_filtered = result;
                result.npad.raw = result.npad.raw & turbo_mask;
                return result;
            }
            last_filtered = {};
            return {};
        }

        const bool can_trigger = !has_arm_epoch || captured_arm_epoch == arm_epoch;
        if (can_trigger && !sequence.Empty()) {
            const bool chord_complete = (npad_raw & sequence.npad) == sequence.npad &&
                                        (home_raw & sequence.home) == sequence.home &&
                                        (capture_raw & sequence.capture) == sequence.capture;
            if (chord_complete) {
                locked = true;
                reopen_on_release = false;
                held_npad = npad_raw;
                held_home = home_raw;
                held_capture = capture_raw;
                fire = callback;
                fire_gen = session_gen;
                last_filtered = {};
                return {};
            }
        }

        FilteredButtons result{};
        result.npad.raw = npad_raw;
        result.home.raw = home_raw;
        result.capture.raw = capture_raw;
        last_filtered = result;
        result.npad.raw = result.npad.raw & turbo_mask;
        return result;
    }

    void ClearLockStateLocked() {
        locked = false;
        reopen_on_release = false;
        held_npad = NpadButton::None;
        held_home = 0;
        held_capture = 0;
    }

    void SyncUnarmedFilteredLocked() {
        last_filtered.npad.raw = last_npad_raw;
        last_filtered.home.raw = last_home_raw;
        last_filtered.capture.raw = last_capture_raw;
    }

    mutable std::mutex mutex;
    Sequence sequence{};
    u64 session_gen{0};
    u64 arm_epoch{0};
    TriggerCallback callback;
    bool armed{false};
    bool locked{false};
    bool reopen_on_release{false};
    NpadButton held_npad{NpadButton::None};
    u64 held_home{0};
    u64 held_capture{0};
    u64 last_sample_seq{0};
    u64 next_published_seq{0};
    NpadButton last_npad_raw{NpadButton::None};
    u64 last_home_raw{0};
    u64 last_capture_raw{0};
    FilteredButtons last_filtered{};
};

// Serializes mutations to a controller's raw button fields and connection flag with strictly
// increasing sequence numbers so capture, ordering and publication match one update (3d-B1).
class OrderedButtonPublisher {
public:
    template <typename MutateFn>
    ReturnToFrontendFilter::ButtonSnapshot Update(MutateFn&& mutate) {
        std::scoped_lock lock{source_mutex};
        ReturnToFrontendFilter::ButtonSnapshot snap = mutate();
        snap.sample_seq = ++next_seq;
        return snap;
    }

    ReturnToFrontendFilter::FilteredButtons Publish(
        ReturnToFrontendFilter& filter, const ReturnToFrontendFilter::ButtonSnapshot& snap,
        NpadButton turbo_mask = static_cast<NpadButton>(~u64{0})) const {
        return filter.FilterButtons(snap.sample_seq, snap.npad, snap.home, snap.capture,
                                    snap.connected, turbo_mask, snap.has_arm_epoch,
                                    snap.captured_arm_epoch);
    }

private:
    mutable std::mutex source_mutex;
    u64 next_seq{0};
};

} // namespace Core::HID
