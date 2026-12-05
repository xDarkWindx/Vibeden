// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <span>
#include <utility>

#include <boost/container/small_vector.hpp>

#include "common/container/unordered_map.h"

namespace VideoCommon {

/// Maps a composite key (such as RenderTargets) to a Value (such as FramebufferId) while indexing
/// each live Value by the non-null Dependencies (ImageViewIds) it references. Deleting a view erases
/// only the values that reference it, keeping removal O(affected) without linear scans of live entries.
template <class Key, class Value, class Dependency, std::size_t InlineDeps = 9>
class FramebufferViewIndex {
public:
    [[nodiscard]] Value Find(const Key& key) const {
        const auto it = key_to_value.find(key);
        return it != key_to_value.end() ? it->second : Value{};
    }

    void Insert(const Key& key, Value value, std::span<const Dependency> deps) {
        if (!bool(value) || entries.contains(value) || key_to_value.contains(key)) {
            return;
        }
        Entry entry{.key = key, .deps = {}};
        for (const Dependency& dep : deps) {
            if (!bool(dep)) {
                continue;
            }
            if (std::ranges::find(entry.deps, dep, &Reference::dep) != entry.deps.end()) {
                continue;
            }
            auto& refs = dependants[dep];
            const std::size_t slot = refs.size();
            refs.push_back(value);
            entry.deps.push_back(Reference{.dep = dep, .slot = slot});
        }
        key_to_value.emplace(key, value);
        entries.emplace(value, std::move(entry));
    }

    template <class Fn>
    void EraseByDependencies(std::span<const Dependency> removed, Fn&& on_erase) {
        for (const Dependency& dep : removed) {
            if (!bool(dep)) {
                continue;
            }
            while (true) {
                const auto dep_it = dependants.find(dep);
                if (dep_it == dependants.end() || dep_it->second.empty()) {
                    break;
                }
                const Value value = dep_it->second.back();
                const auto entry_it = entries.find(value);
                if (entry_it == entries.end()) {
                    dep_it->second.pop_back();
                    if (dep_it->second.empty()) {
                        dependants.erase(dep_it);
                    }
                    continue;
                }
                Entry entry = std::move(entry_it->second);
                key_to_value.erase(entry.key);
                entries.erase(entry_it);

                for (const Reference& used : entry.deps) {
                    const auto used_it = dependants.find(used.dep);
                    if (used_it == dependants.end()) {
                        continue;
                    }
                    auto& keys = used_it->second;
                    if (used.slot + 1 != keys.size()) {
                        const Value moved_value = keys.back();
                        keys[used.slot] = moved_value;
                        if (const auto moved_it = entries.find(moved_value);
                            moved_it != entries.end()) {
                            const auto binding =
                                std::ranges::find(moved_it->second.deps, used.dep, &Reference::dep);
                            if (binding != moved_it->second.deps.end()) {
                                binding->slot = used.slot;
                            }
                        }
                    }
                    keys.pop_back();
                    if (keys.empty()) {
                        dependants.erase(used_it);
                    }
                }
                on_erase(value);
            }
        }
    }

    [[nodiscard]] std::size_t size() const noexcept {
        return entries.size();
    }

private:
    struct Reference {
        Dependency dep{};
        std::size_t slot{};
    };

    struct Entry {
        Key key{};
        boost::container::small_vector<Reference, InlineDeps> deps;
    };

    ::Common::unordered_map<Key, Value> key_to_value;
    ::Common::unordered_map<Value, Entry> entries;
    ::Common::unordered_map<Dependency, boost::container::small_vector<Value, 2>> dependants;
};

} // namespace VideoCommon
