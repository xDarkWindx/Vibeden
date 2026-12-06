// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.143 (BW1): the type of buffer_cache.mutex. The recursive mutex of before, with two hooks
// of the write states' holder (buffer_write_states.h): the outermost take and the outermost release. The lock is taken in
// some 55 places of the Vulkan path, so the hooks ride on the type and no site changes (scoped_lock, unique_lock and
// std::lock reach lock, unlock and try_lock).
//
// With no keeper (cpu_write_buffer_notice=locked, the default, and OpenGL) a take and a release cost one test of a pointer
// each, besides the mutex. The keeper is attached once, by the buffer cache's constructor, before any other thread can
// take the lock; `depth` is guarded by the mutex itself.

#include <cstdint>

#include "common/spin_recursive_mutex.h"
#include "video_core/buffer_cache/buffer_write_states.h"

namespace VideoCommon {

class BufferCacheMutex {
public:
    void lock() {
        inner.lock();
        if (keeper != nullptr) [[unlikely]] {
            Enter();
        }
    }

    [[nodiscard]] bool try_lock() {
        if (!inner.try_lock()) {
            return false;
        }
        if (keeper != nullptr) [[unlikely]] {
            Enter();
        }
        return true;
    }

    void unlock() {
        if (keeper != nullptr) [[unlikely]] {
            Leave();
        }
        inner.unlock();
    }

    /// Before any other thread can take the lock, with the lock free.
    void Attach(BufferWriteStateKeeper* keeper_) noexcept {
        keeper = keeper_;
    }
    [[nodiscard]] BufferWriteStateKeeper* Keeper() const noexcept {
        return keeper;
    }

private:
    void Enter() {
        if (depth++ == 0) {
            keeper->OnOutermostTake();
        }
    }
    /// The release hook runs while `depth` is still 1, so a take inside it (none today) does not run the hooks again.
    void Leave() {
        if (depth == 1) {
            keeper->OnOutermostRelease();
        }
        --depth;
    }

    Common::SpinRecursiveMutex inner;
    BufferWriteStateKeeper* keeper{};
    std::uint32_t depth{};
};

} // namespace VideoCommon
