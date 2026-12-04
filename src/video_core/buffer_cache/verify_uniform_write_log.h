// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <mutex>
#include <optional>

#include "common/common_types.h"

namespace VideoCommon {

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
