// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// V2.1 (docs/speed-round.md): the reverse index of the texture cache's per-channel maps descriptor -> image view
// (TextureCacheChannelInfo::image_views). Deleting an image erased the entries pointing to its views by scanning every
// active channel's map; the index keeps, per view, the (channel, descriptor) entries recorded for it and erases just
// those. Our port of Frizti/Fritchii 3871de9d (Eglantine c3d22e8e), as a pure structure so the cloud test
// (src/tests/video_core/view_descriptor_index.cpp) runs this code against the scan it replaces.
//
// Contract, from the caller (TextureCache):
//  - Record is called for every entry that enters a channel's map, with the value it gets. An entry whose value is
//    a view that is never removed (the null view, which belongs to no image) may be left out.
//  - Remove is called with the views being deleted, before their ids can be reused, and with the active channels.
// Entries of channels that are no longer active are skipped (their maps are not touched), like the scan did; a
// recorded entry that was erased since, or that points to another view since, is skipped too. So the stale records
// that channel removal and slot reuse leave behind are harmless, and they are dropped with their view.

#include <algorithm>
#include <cstddef>
#include <span>
#include <unordered_map>
#include <utility>

#include <boost/container/small_vector.hpp>

namespace VideoCommon {

template <class ViewId, class Descriptor>
class ViewDescriptorIndex {
public:
    /// The entry `descriptor` of channel `channel`'s map now points to `view`.
    void Record(ViewId view, std::size_t channel, const Descriptor& descriptor) {
        refs[view].emplace_back(channel, descriptor);
    }

    /// Erases from the maps of the channels in `active_channels` (map_of(channel) gives the map) the entries that
    /// point to one of `removed_views`, and forgets those views.
    template <class MapOf>
    void Remove(std::span<const ViewId> removed_views, std::span<const std::size_t> active_channels, MapOf&& map_of) {
        for (const ViewId removed : removed_views) {
            const auto found = refs.find(removed);
            if (found == refs.end()) {
                continue;
            }
            for (const auto& [channel, descriptor] : found->second) {
                if (std::ranges::find(active_channels, channel) == active_channels.end()) {
                    continue;
                }
                auto& map = map_of(channel);
                if (const auto it = map.find(descriptor); it != map.end() && it->second == removed) {
                    map.erase(it);
                }
            }
            refs.erase(found);
        }
    }

    /// Views with records, for the tests.
    [[nodiscard]] std::size_t Views() const noexcept {
        return refs.size();
    }

private:
    std::unordered_map<ViewId, boost::container::small_vector<std::pair<std::size_t, Descriptor>, 2>> refs;
};

} // namespace VideoCommon
