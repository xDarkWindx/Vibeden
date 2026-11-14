// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// V2.1 (docs/speed-round.md): the REAL video_core/texture_cache/view_descriptor_index.h (ported from Frizti/Fritchii
// 3871de9d) against the scan TextureCache::RemoveImageViewReferences made before (4aa2d554, frozen below). Two copies
// of the texture cache's channel state, one per side, live through the same random sequence of what the cache does
// to them: an entry enters a channel's map (VisitImageView's try_emplace, with a view that is new or one that already
// exists, or the null view), views are deleted (and their ids reused, as the slot vector does), a channel is created
// (in a freed slot, with an empty map, or at the end) or erased (ChannelSetupCaches). After every step every
// channel's map must be the same on both sides. Run by tools/cq-harness and by tests.exe.

#include <algorithm>
#include <deque>
#include <random>
#include <span>
#include <unordered_map>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/types.h"
#include "video_core/texture_cache/view_descriptor_index.h"
#include "video_core/textures/texture.h"

namespace {

using VideoCommon::ImageViewId;
using VideoCommon::NULL_IMAGE_VIEW_ID;
using Tegra::Texture::TICEntry;
// The cache's map type, with a local hash: std::hash<TICEntry> is defined in texture.cpp, which the harness does not link.
struct EntryHash {
    size_t operator()(const TICEntry& entry) const noexcept {
        return std::hash<u64>{}(entry.raw[0] ^ (entry.raw[3] << 1));
    }
};
using Map = std::unordered_map<TICEntry, ImageViewId, EntryHash>;

// The channel side of ChannelSetupCaches (channel_state_cache.inc): slots reused from the front of the free list.
struct Channels {
    std::deque<Map> storage;
    std::deque<size_t> free_ids;
    std::vector<size_t> active;

    size_t Create() {
        if (!free_ids.empty()) {
            const size_t id = free_ids.front();
            free_ids.pop_front();
            storage[id] = Map{}; // CreateChannel constructs a new state in the slot
            active.push_back(id);
            return id;
        }
        storage.emplace_back();
        active.push_back(storage.size() - 1);
        return storage.size() - 1;
    }

    void Erase(size_t id) {
        free_ids.push_back(id);
        active.erase(std::find(active.begin(), active.end(), id));
    }
};

// RemoveImageViewReferences as of 4aa2d554. Do not update it: it is the oracle.
void FrozenScan(Channels& channels, std::span<const ImageViewId> removed_views) {
    for (size_t c : channels.active) {
        auto& image_views = channels.storage[c];
        auto it = image_views.begin();
        while (it != image_views.end()) {
            const auto found = std::ranges::find(removed_views, it->second);
            if (found != removed_views.end()) {
                it = image_views.erase(it);
            } else {
                ++it;
            }
        }
    }
}

// Ids as Common::SlotVector hands them out: the lowest free one first.
struct ViewIds {
    std::vector<bool> live{true}; // 0 is the null view, never deleted

    ImageViewId Insert() {
        const auto it = std::find(live.begin() + 1, live.end(), false);
        const size_t index = static_cast<size_t>(it - live.begin());
        if (it == live.end()) {
            live.push_back(true);
        } else {
            *it = true;
        }
        return ImageViewId{static_cast<u32>(index)};
    }

    std::vector<ImageViewId> Live() const {
        std::vector<ImageViewId> ids;
        for (size_t i = 1; i < live.size(); ++i) {
            if (live[i]) {
                ids.push_back(ImageViewId{static_cast<u32>(i)});
            }
        }
        return ids;
    }
};

TICEntry Descriptor(u64 key) {
    TICEntry entry{};
    entry.raw[0] = key;
    entry.raw[3] = key * 0x9e3779b97f4a7c15ULL;
    return entry;
}

void Run(u32 seed, int steps) {
    std::mt19937 rng{seed};
    Channels scan_side, index_side;
    VideoCommon::ViewDescriptorIndex<ImageViewId, TICEntry> index;
    ViewIds views;
    const size_t first = scan_side.Create();
    REQUIRE(index_side.Create() == first);
    std::uniform_int_distribution<int> op{0, 99};
    for (int step = 0; step < steps; ++step) {
        const int what = op(rng);
        INFO("seed " << seed << " step " << step << " op " << what);
        if (what < 55 && !scan_side.active.empty()) {
            // VisitImageView: a new entry of the current channel gets a view (an existing one, a new one or the null
            // view); an entry already there is kept as it is.
            const size_t channel = scan_side.active[rng() % scan_side.active.size()];
            const TICEntry descriptor = Descriptor(rng() % 48);
            const auto [scan_it, scan_new] = scan_side.storage[channel].try_emplace(descriptor);
            const auto [index_it, index_new] = index_side.storage[channel].try_emplace(descriptor);
            REQUIRE(scan_new == index_new);
            if (scan_new) {
                const std::vector<ImageViewId> live = views.Live();
                const u32 pick = static_cast<u32>(rng() % 10);
                const ImageViewId view = pick == 0                    ? NULL_IMAGE_VIEW_ID
                                         : pick < 5 && !live.empty() ? live[rng() % live.size()]
                                                                      : views.Insert();
                scan_it->second = view;
                index_it->second = view;
                if (view != NULL_IMAGE_VIEW_ID) {
                    index.Record(view, channel, descriptor);
                }
            }
        } else if (what < 80) {
            // DeleteImage or InvalidateScale: the views of one image (one to three, sometimes one twice).
            std::vector<ImageViewId> live = views.Live();
            if (live.empty()) {
                continue;
            }
            std::shuffle(live.begin(), live.end(), rng);
            live.resize(std::min<size_t>(live.size(), 1 + rng() % 3));
            if (rng() % 8 == 0) {
                live.push_back(live.front());
            }
            FrozenScan(scan_side, live);
            index.Remove(std::span<const ImageViewId>{live}, std::span<const size_t>{index_side.active},
                         [&](size_t c) -> Map& { return index_side.storage[c]; });
            for (const ImageViewId id : live) {
                views.live[id.index] = false;
            }
        } else if (what < 90) {
            REQUIRE(scan_side.Create() == index_side.Create());
        } else if (!scan_side.active.empty()) {
            const size_t channel = scan_side.active[rng() % scan_side.active.size()];
            scan_side.Erase(channel);
            index_side.Erase(channel);
        }
        REQUIRE(scan_side.storage.size() == index_side.storage.size());
        for (size_t c = 0; c < scan_side.storage.size(); ++c) {
            INFO("channel " << c);
            REQUIRE(scan_side.storage[c] == index_side.storage[c]);
        }
    }
}

TEST_CASE("view descriptor index: removal erases what the scan erased", "[view-descriptor-index]") {
    for (u32 seed = 1; seed <= 300; ++seed) {
        Run(seed, 600);
    }
}

TEST_CASE("view descriptor index: inactive channels and stale records are left alone", "[view-descriptor-index]") {
    VideoCommon::ViewDescriptorIndex<ImageViewId, TICEntry> index;
    std::vector<Map> maps(2);
    const ImageViewId a{1}, b{2};
    maps[0][Descriptor(1)] = a;
    index.Record(a, 0, Descriptor(1));
    maps[1][Descriptor(1)] = a;
    index.Record(a, 1, Descriptor(1));
    // Entry 2 of channel 0 was recorded for a, then erased and given b.
    index.Record(a, 0, Descriptor(2));
    maps[0][Descriptor(2)] = b;
    index.Record(b, 0, Descriptor(2));
    const std::vector<size_t> active{0};
    const std::vector<ImageViewId> removed{a};
    index.Remove(std::span<const ImageViewId>{removed}, std::span<const size_t>{active},
                 [&](size_t c) -> Map& { return maps[c]; });
    // Compared as whole maps: a lookup that throws would not count as a failed assertion.
    REQUIRE(maps[0] == Map{{Descriptor(2), b}});
    REQUIRE(maps[1] == Map{{Descriptor(1), a}}); // Channel 1 is not active: kept, as the scan kept it
    REQUIRE(index.Views() == 1);              // a forgotten, b kept
}

} // namespace
