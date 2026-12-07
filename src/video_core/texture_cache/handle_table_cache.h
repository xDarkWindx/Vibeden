// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstring>
#include <deque>
#include <span>
#include <vector>

#include "common/cityhash.h"
#include "common/common_types.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/texture_cache/compact_texture_table.h"

namespace VideoCommon {

/// What a decoded handle table is a pure function of, besides its bytes (TC-M1, docs/draw-path-plan.md 32.96 item 2).
struct HandleTableKey {
    Shader::BufferTextureSource source{};
    u32 count{};
    bool via_header_index{};
    u32 tic_limit{};
    u32 tsc_limit{};

    [[nodiscard]] bool operator==(const HandleTableKey&) const = default;
};

/// The decoded tables of one pipeline's buffer-backed (and constant buffer array) texture descriptors, `kWays` per descriptor,
/// least recently used out. DP0 (docs/findings.md) measured that the table of a descriptor repeats from one draw to the next
/// 54% of the time with one way and 70% with four in the Ocarina (23-30% against 45% in Fortune's Weave).
///
/// A hit is decided on the most recent way with one pass over the bytes (`memcmp`), without hashing them (BC4-D2): the
/// common draw repeats its last table. Only when that misses are the bytes hashed once (CityHash64), to filter the other ways
/// before their `memcmp`, and the hash is kept for the entry the miss fills. Tables of more than kMaxMultiWayBytes use
/// only the most recent way, so a few large tables do not pin RAM.
///
/// Entries are filled in place: the vectors keep their capacity, and the compact table keeps the descriptors it wrote
/// (CompactTextureTable::Build leaves `descriptor_cache` with `current == false`, so PatchCompactElements still patches only
/// what changed). No dead copy of the handles or of the exclusions is kept: the caller decodes into scratch it reuses.
/// Groups live in a deque and entries in arrays, so the compact table of an entry stays where draws point at it.
/// Owner: whoever runs the pipeline's texture side (DrawSides::Site::PipelineHandleCache); not thread safe by itself.
/// `Bytes` is std::vector<u8>; a test puts a vector with another growth policy in its place (BC4-B1, 32.109).
template <size_t kWays = 4, class Bytes = std::vector<u8>>
class HandleTableCache {
    static_assert(kWays >= 1 && kWays <= 255);

public:
    static constexpr size_t kMaxMultiWayBytes = 64 * 1024;
    static constexpr u8 kNoWay = 0xff;

    struct Entry {
        HandleTableKey key;
        bool valid{};
        bool cacheable{};    ///< The bytes are everything the table reads: a later draw with the same bytes may reuse it
        u64 bytes_hash{};    ///< CityHash64 of `bytes` (0 for a table that was not hashed: only the most recent way holds it)
        u64 shared_id{};     ///< Monotonic SharedBlockBytes::id when matched against an immutable snapshot (0 = none)
        Bytes bytes;
        CompactTextureTable compact; ///< The handles as distinct pairs, and the descriptors written for them

        /// Gives back what a large table held: the bytes and every vector of the compact table, descriptors included (they
        /// were written for a table that is gone; a refill starts them again).
        void ReleaseStorage() {
            valid = false;
            shared_id = 0;
            Bytes().swap(bytes);
            compact = CompactTextureTable{};
        }
    };

    struct Group {
        const void* desc{};
        std::array<Entry, kWays> ways;
        std::array<u8, kWays> order{}; ///< Way numbers, most recent first
        /// The one way that may hold the storage of a table of more than kMaxMultiWayBytes (BC4-B1); kNoWay: none.
        u8 large_way{kNoWay};
        Group() {
            for (size_t i = 0; i < kWays; ++i) {
                order[i] = static_cast<u8>(i);
            }
        }
        [[nodiscard]] Entry& Mru() noexcept {
            return ways[order[0]];
        }
    };

    /// What one lookup did, for the statistics and the tests.
    struct Counters {
        u64 mru_hits{};   ///< The last table again: one pass over the bytes, no hash
        u64 other_hits{}; ///< An older way of the group
        u64 misses{};
        u64 hashes{};     ///< CityHash64 runs (a miss of the most recent way, small tables only)
    };

    struct Probe {
        Entry* hit{}; ///< The entry whose table the draw reuses, now the most recent; null on a miss
        u64 hash{};   ///< Of `view` when it was hashed (a miss of the most recent way); hand it to Fill
    };

    /// The group of a descriptor, made at its first table. A linear scan: a pipeline has a handful.
    [[nodiscard]] Group& GroupOf(const void* desc) {
        for (Group& group : groups) {
            if (group.desc == desc) {
                return group;
            }
        }
        Group& group = groups.emplace_back();
        group.desc = desc;
        return group;
    }

    /// Looks for a table with `key` and exactly the bytes of `view`. Entries that are not `cacheable` never match.
    /// When `shared_id != 0` (immutable zero-copy SharedBlockBytes snapshot), matches by O(1) integer ID across all
    /// ways before touching `memcmp` or `CityHash64`.
    [[nodiscard]] Probe Find(Group& group, const HandleTableKey& key, std::span<const u8> view, u64 shared_id = 0) {
        Entry& mru = group.Mru();
        if (shared_id != 0) {
            if (mru.valid && mru.cacheable && mru.shared_id == shared_id && mru.key == key) {
                ++counters.mru_hits;
                return {&mru, 0};
            }
            for (size_t rank = 1; rank < kWays; ++rank) {
                Entry& way = group.ways[group.order[rank]];
                if (way.valid && way.cacheable && way.shared_id == shared_id && way.key == key) {
                    Promote(group, rank);
                    ++counters.other_hits;
                    return {&way, 0};
                }
            }
        }
        if (Matches(mru, key, view)) {
            if (shared_id != 0) {
                mru.shared_id = shared_id;
            }
            ++counters.mru_hits;
            return {&mru, 0};
        }
        Probe probe;
        if (view.size() > kMaxMultiWayBytes) {
            // A large table is not hashed, but its way is known: it may not be the most recent one.
            if (group.large_way != kNoWay && group.large_way != group.order[0] && Matches(group.ways[group.large_way], key, view)) {
                if (shared_id != 0) {
                    group.ways[group.large_way].shared_id = shared_id;
                }
                for (size_t rank = 1; rank < kWays; ++rank) {
                    if (group.order[rank] == group.large_way) {
                        Promote(group, rank);
                        break;
                    }
                }
                ++counters.other_hits;
                probe.hit = &group.Mru();
                return probe;
            }
        } else {
            probe.hash = Common::CityHash64(reinterpret_cast<const char*>(view.data()), view.size());
            ++counters.hashes;
            for (size_t rank = 1; rank < kWays; ++rank) {
                Entry& way = group.ways[group.order[rank]];
                if (way.valid && way.bytes_hash == probe.hash && Matches(way, key, view)) {
                    if (shared_id != 0) {
                        way.shared_id = shared_id;
                    }
                    Promote(group, rank);
                    ++counters.other_hits;
                    probe.hit = &way;
                    return probe;
                }
            }
        }
        ++counters.misses;
        return probe;
    }

    /// After a miss and a decode that did not throw: claims the entry the table is built into and calls `build(entry.compact)`
    /// to build it. The entry is `valid` only after `build` returned (BC4-B2): an exception from it, or from the copy of the
    /// bytes, leaves the way invalid, so the next lookup of the same key is a miss and never a table half built. A small
    /// table replaces an unused way, or the least recently used; a table of more than kMaxMultiWayBytes goes to the group's
    /// one large way (the least recently used the first time), so at most one way of a group ever holds that much storage
    /// (BC4-B1): a small table that takes the large way gives its storage back first. The way becomes the most recent.
    template <class Build>
    [[nodiscard]] Entry& Fill(Group& group, const HandleTableKey& key, bool cacheable, std::span<const u8> view, u64 hash,
                              Build&& build, u64 shared_id = 0) {
        const bool large = view.size() > kMaxMultiWayBytes;
        size_t rank = kWays - 1; // the least recently used way: the ways never filled sit at the end of the order (it starts
                                 // as 0, 1, 2, ... and a fill moves its way to the front), so they are taken before any
                                 // table is evicted
        if (large && group.large_way != kNoWay) {
            for (rank = 0; group.order[rank] != group.large_way; ++rank) {
            }
        }
        Promote(group, rank);
        Entry& entry = group.Mru();
        entry.valid = false; // until the table is built
        entry.shared_id = 0;
        if (group.large_way == group.order[0] && !large) {
            entry.ReleaseStorage(); // the large way takes a small table: its large storage goes
            group.large_way = kNoWay;
        }
        if (large) {
            group.large_way = group.order[0];
        }
        entry.key = key;
        entry.cacheable = cacheable;
        if (!large && view.size() > entry.bytes.capacity()) {
            // BC4-B1 (32.109): assign grows geometrically on MSVC (VS 2022 17.14: max(size, capacity * 1.5)), so a small way
            // with 48 KiB would keep 72 KiB for a table of 56 KiB. reserve does not (std::allocator: exactly the size);
            // cleared first, so nothing old is copied.
            entry.bytes.clear();
            entry.bytes.reserve(view.size());
        }
        entry.bytes.assign(view.begin(), view.end());
        entry.bytes_hash = large ? 0 : hash;
        entry.shared_id = shared_id;
        build(entry.compact);
        entry.valid = true;
        return entry;
    }

    /// For the tests and the statistics: the ways of a group that keep storage of more than kMaxMultiWayBytes.
    [[nodiscard]] static size_t LargeStorageWays(const Group& group) {
        size_t ways = 0;
        for (const Entry& entry : group.ways) {
            ways += entry.bytes.capacity() > kMaxMultiWayBytes ? 1 : 0;
        }
        return ways;
    }

    [[nodiscard]] const Counters& Stats() const noexcept {
        return counters;
    }
    [[nodiscard]] size_t GroupCount() const noexcept {
        return groups.size();
    }

private:
    [[nodiscard]] static bool Matches(const Entry& entry, const HandleTableKey& key, std::span<const u8> view) {
        return entry.valid && entry.cacheable && entry.key == key && entry.bytes.size() == view.size() &&
               (view.empty() || std::memcmp(entry.bytes.data(), view.data(), view.size()) == 0);
    }
    /// Moves the way at `rank` of the order to the front.
    static void Promote(Group& group, size_t rank) noexcept {
        const u8 way = group.order[rank];
        for (size_t i = rank; i > 0; --i) {
            group.order[i] = group.order[i - 1];
        }
        group.order[0] = way;
    }

    std::deque<Group> groups;
    Counters counters;
};

} // namespace VideoCommon
