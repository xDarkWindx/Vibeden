// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>

#include "common/common_funcs.h"
#include "common/common_types.h"

namespace VideoCommon {

enum class QueryFlagBits : u32 {
    HasTimestamp = 1 << 0,       ///< Indicates if this query has a timestamp.
    IsFinalValueSynced = 1 << 1, ///< Indicates if the query has been synced in the host
    IsHostSynced = 1 << 2,       ///< Indicates if the query has been synced in the host
    IsGuestSynced = 1 << 3,      ///< Indicates if the query has been synced with the guest.
    IsHostManaged = 1 << 4,      ///< Indicates if this query points to a host query
    IsRewritten = 1 << 5,        ///< Indicates if this query was rewritten by another query
    IsInvalidated = 1 << 6,      ///< Indicates the value of th query has been nullified.
    IsOrphan = 1 << 7,           ///< Indicates the query has not been set by a guest query.
    IsFence = 1 << 8,            ///< Indicates the query is a fence.
};
DECLARE_ENUM_FLAG_OPERATORS(QueryFlagBits)

/// The flags of a query are written by several threads without a common lock: the producer marks
/// IsRewritten/IsInvalidated, the fencing thread and the streamers mark IsFinalValueSynced and
/// IsHostSynced, and the fence operation reads them (7.5.13). Each |= / &= is one atomic RMW
/// (acq_rel) and every read is an acquire load, so the value a streamer stored before marking
/// IsFinalValueSynced is visible to whoever reads the flag. The call sites keep the plain forms
/// `flags |= Bit` and `True(flags & Bit)`.
class AtomicQueryFlags {
public:
    constexpr AtomicQueryFlags() noexcept = default;
    constexpr AtomicQueryFlags(QueryFlagBits value) noexcept : bits{static_cast<u32>(value)} {}
    AtomicQueryFlags(const AtomicQueryFlags& other) noexcept : bits{other.RawLoad()} {}
    AtomicQueryFlags& operator=(const AtomicQueryFlags& other) noexcept {
        bits.store(other.RawLoad(), std::memory_order_release);
        return *this;
    }
    AtomicQueryFlags& operator=(QueryFlagBits value) noexcept {
        bits.store(static_cast<u32>(value), std::memory_order_release);
        return *this;
    }
    operator QueryFlagBits() const noexcept {
        return static_cast<QueryFlagBits>(RawLoad());
    }
    AtomicQueryFlags& operator|=(QueryFlagBits value) noexcept {
        bits.fetch_or(static_cast<u32>(value), std::memory_order_acq_rel);
        return *this;
    }
    AtomicQueryFlags& operator&=(QueryFlagBits value) noexcept {
        bits.fetch_and(static_cast<u32>(value), std::memory_order_acq_rel);
        return *this;
    }

private:
    u32 RawLoad() const noexcept {
        return bits.load(std::memory_order_acquire);
    }
    std::atomic<u32> bits{};
};

class QueryBase {
public:
    DAddr guest_address{};
    AtomicQueryFlags flags{};
    u64 value{};
    u32 report_version{}; ///< EDEN_REPORT_VERSION_READ (report_versions.h): published with the value; 0 untracked

protected:
    // Default constructor
    QueryBase() = default;

    // Parameterized constructor
    QueryBase(DAddr address, QueryFlagBits flags_, u64 value_)
        : guest_address(address), flags(flags_), value{value_} {}
};

class GuestQuery : public QueryBase {
public:
    // Parameterized constructor
    GuestQuery(bool isLong, VAddr address, u64 queryValue)
        : QueryBase(address, QueryFlagBits::IsFinalValueSynced, queryValue) {
        if (isLong) {
            flags |= QueryFlagBits::HasTimestamp;
        }
    }
};

class HostQueryBase : public QueryBase {
public:
    // Default constructor
    HostQueryBase() : QueryBase(0, QueryFlagBits::IsHostManaged | QueryFlagBits::IsOrphan, 0) {}

    // Parameterized constructor
    HostQueryBase(bool has_timestamp, VAddr address)
        : QueryBase(address, QueryFlagBits::IsHostManaged, 0), start_bank_id{}, size_banks{},
          start_slot{}, size_slots{} {
        if (has_timestamp) {
            flags |= QueryFlagBits::HasTimestamp;
        }
    }

    u32 start_bank_id{};
    u32 size_banks{};
    size_t start_slot{};
    size_t size_slots{};
};

} // namespace VideoCommon
