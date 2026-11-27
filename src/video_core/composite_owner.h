// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>

// Inventory 7.8, step 1: observe which thread runs Composite relative to the thread that runs TickWork.
//
// The "owner" is defined by this diagnostic as the thread that executes GPU::TickWork (the sync operations and
// the rasterizer). A syncpoint action can run Composite on whoever increments the syncpoint instead. This
// header only records and compares; it never changes who runs what, in which order, or under which lock.
namespace VideoCommon::CompositeOwner {

/// The calling thread's token, made at its first use. Writable only so that a thread lent another's work can act as
/// it: the render thread takes the lending thread's token for a lent packet and gives its own back after
/// (video_core/render_thread.h LentIdentity, docs/draw-path-plan.md 29 E2). Nothing else writes it.
[[nodiscard]] inline std::uint64_t& ThreadToken() noexcept {
    static std::atomic<std::uint64_t> next{1};
    thread_local std::uint64_t token = next.fetch_add(1, std::memory_order_relaxed);
    return token;
}

/// A process-unique, non-zero token for the calling thread (thread ids are not guaranteed non-zero or unique
/// after a thread ends; a token is never reused).
[[nodiscard]] inline std::uint64_t CurrentThreadToken() noexcept {
    return ThreadToken();
}

enum class Verdict : std::uint8_t {
    Owner,    ///< the caller is the thread that last ran TickWork
    OffOwner, ///< another thread
    NoOwner,  ///< no TickWork has run yet: nothing to compare with (counted apart, never "matches")
};

struct Observation {
    Verdict verdict = Verdict::Owner;
    bool first = false;                ///< first time this verdict kind is seen in the session: log it
    std::uint64_t owner = 0;           ///< token of the owner at the time (0 when none)
    std::uint64_t current = 0;
};

class Tracker {
public:
    /// Called at the start of TickWork. Overwrites: a split toggle moves the owner at the next TickWork.
    void RecordOwner() noexcept {
        owner_.store(CurrentThreadToken(), std::memory_order_release);
    }

    /// Called right before each Composite, on the thread that is about to run it.
    [[nodiscard]] Observation Check() noexcept {
        Observation out;
        out.current = CurrentThreadToken();
        out.owner = owner_.load(std::memory_order_acquire);
        if (out.owner == 0) {
            out.verdict = Verdict::NoOwner;
            out.first = !warned_no_owner_.exchange(true, std::memory_order_relaxed);
            no_owner_.fetch_add(1, std::memory_order_relaxed);
        } else if (out.owner != out.current) {
            out.verdict = Verdict::OffOwner;
            out.first = !warned_off_owner_.exchange(true, std::memory_order_relaxed);
            off_owner_.fetch_add(1, std::memory_order_relaxed);
        }
        return out;
    }

    /// Whether the calling thread is the one that last ran TickWork, asked without counting or logging (Check() does both, once
    /// per Composite). False before any TickWork ran: with no owner nothing is proven.
    [[nodiscard]] bool IsCurrentOwner() const noexcept {
        const std::uint64_t owner = owner_.load(std::memory_order_acquire);
        return owner != 0 && owner == CurrentThreadToken();
    }

    [[nodiscard]] std::uint64_t OffOwnerCount() const noexcept {
        return off_owner_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t NoOwnerCount() const noexcept {
        return no_owner_.load(std::memory_order_relaxed);
    }

private:
    std::atomic<std::uint64_t> owner_{0};
    std::atomic<std::uint64_t> off_owner_{0};
    std::atomic<std::uint64_t> no_owner_{0};
    std::atomic<bool> warned_off_owner_{false};
    std::atomic<bool> warned_no_owner_{false};
};

} // namespace VideoCommon::CompositeOwner
