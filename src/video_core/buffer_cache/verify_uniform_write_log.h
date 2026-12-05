// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <mutex>
#include <optional>

#include "common/common_types.h"

namespace VideoCommon {

/// Lock-free 256-slot bitmasked queue of external RAM write page ranges published without buffer_cache.mutex.
/// Replaces linear scanning of 64 seq_cst atomics with 4 bitmask words (256 slots, 4x fewer slot collisions).
/// Publish() returns true on overflow/collision so the caller bumps its global epoch instead.
class ExternalUniformPageQueue {
public:
    static constexpr std::size_t kSlots = 256;
    static constexpr std::size_t kMaskWords = kSlots / 64;
    static_assert((kSlots & (kSlots - 1)) == 0 && kSlots == kMaskWords * 64);

    [[nodiscard]] bool Publish(DAddr addr, u64 size) noexcept {
        if (size == 0) {
            return false;
        }
        if (addr + size < addr) {
            return true;
        }
        const u64 first_page = addr >> 12;
        const DAddr last_addr = addr + size - 1;
        const u64 pages = (last_addr >> 12) - first_page + 1;
        if (pages > 0xffff || (first_page >> 48) != 0) {
            return true;
        }
        const u64 packed = (first_page << 16) | pages;
        const std::size_t slot = static_cast<std::size_t>(first_page & (kSlots - 1));
        auto& entry = entries[slot];
        u64 expected = 0;
        if (!entry.compare_exchange_strong(expected, packed, std::memory_order_seq_cst) &&
            expected != packed) {
            return true;
        }
        mask[slot >> 6].fetch_or(u64{1} << (slot & 63), std::memory_order_seq_cst);
        has_pending.store(true, std::memory_order_seq_cst);
        return false;
    }

    template <typename OnRange>
    void Drain(OnRange&& on_range) noexcept {
        if (!has_pending.load(std::memory_order_acquire)) [[likely]] {
            return;
        }
        // Pair the clear and bitmask scan with Publish()'s slot/mask publication and flag store under seq_cst.
        has_pending.store(false, std::memory_order_seq_cst);
        for (std::size_t w = 0; w < kMaskWords; ++w) {
            if (mask[w].load(std::memory_order_seq_cst) == 0) {
                continue;
            }
            u64 bits = mask[w].exchange(0, std::memory_order_seq_cst);
            while (bits != 0) {
                const std::size_t bit = static_cast<std::size_t>(std::countr_zero(bits));
                bits &= bits - 1;
                const u64 packed = entries[(w << 6) + bit].exchange(0, std::memory_order_seq_cst);
                if (packed != 0) {
                    on_range((packed >> 16) << 12, (packed & 0xffff) << 12);
                }
            }
        }
    }

private:
    alignas(64) std::array<std::atomic<u64>, kSlots> entries{};
    alignas(64) std::array<std::atomic<u64>, kMaskWords> mask{};
    alignas(64) std::atomic<bool> has_pending{false};
};

/// Orders external RAM writes against the diagnostic reads of retained uniforms.
class VerifyUniformWriteLog {
public:
    enum class Mismatch {
        ConcurrentExternalWrite,
        Overflow,
        GlobalEpoch,
        MissedInvalidation,
    };

    class WriteScope {
    public:
        explicit WriteScope(VerifyUniformWriteLog* log_) : log{log_} {
            if (log) {
                std::scoped_lock lock{log->mutex};
                ++log->inflight_writers;
            }
        }

        ~WriteScope() {
            if (log) {
                std::scoped_lock lock{log->mutex};
                --log->inflight_writers;
            }
        }

        WriteScope(const WriteScope&) = delete;
        WriteScope& operator=(const WriteScope&) = delete;

    private:
        VerifyUniformWriteLog* log;
    };

    /// The callback publishes the invalidation, without logging, before the sequence advances.
    template <typename Publish>
    void PublishWrite(DAddr start, DAddr end, Publish&& publish, bool approximate = false) {
        std::scoped_lock lock{mutex};
        const bool global = publish();
        ++sequence;
        ring[(sequence - 1) % ring.size()] = {start, end, global, approximate};
    }

    /// The callback drains invalidations without allocating or logging.
    template <typename Drain>
    u64 DrainStage(Drain&& drain) {
        std::scoped_lock lock{mutex};
        drain();
        return sequence;
    }

    /// The callback copies bytes without allocating or logging. Report errors after this returns.
    template <typename Copy>
    std::optional<u64> Read(Copy&& copy) {
        std::scoped_lock lock{mutex};
        if (inflight_writers != 0) {
            return std::nullopt;
        }
        copy();
        return sequence;
    }

    Mismatch Classify(u64 stage_drain_seq, u64 read_end_seq, DAddr start, DAddr end) {
        std::scoped_lock lock{mutex};
        if (read_end_seq <= stage_drain_seq) {
            return Mismatch::MissedInvalidation;
        }

        const u64 oldest = sequence > ring.size() ? sequence - ring.size() + 1 : 1;
        const u64 first = stage_drain_seq + 1;
        bool global = false;
        for (u64 id = first < oldest ? oldest : first; id <= read_end_seq; ++id) {
            const auto& entry = ring[(id - 1) % ring.size()];
            const bool overlaps = entry.start < end && start < entry.end;
            if (!entry.global && !entry.approximate && overlaps) {
                return Mismatch::ConcurrentExternalWrite;
            }
            global |= entry.global || (entry.approximate && overlaps);
        }
        if (oldest > first) {
            return Mismatch::Overflow;
        }
        return global ? Mismatch::GlobalEpoch : Mismatch::MissedInvalidation;
    }

private:
    struct Entry {
        DAddr start;
        DAddr end;
        bool global;
        bool approximate;
    };

    std::mutex mutex;
    u64 sequence{};
    u32 inflight_writers{};
    std::array<Entry, 512> ring{};
};

} // namespace VideoCommon
