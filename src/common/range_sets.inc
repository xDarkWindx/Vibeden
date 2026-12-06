// SPDX-FileCopyrightText: 2024 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

#include <boost/icl/interval.hpp>
#include <boost/icl/interval_base_set.hpp>
#include <boost/icl/interval_map.hpp>
#include <boost/icl/split_interval_map.hpp>
#include <boost/pool/pool.hpp>
#include <boost/pool/pool_alloc.hpp>
#include <boost/pool/poolfwd.hpp>

#include "common/range_sets.h"

namespace Common {

namespace {
template <class T>
using RangeSetsAllocator =
    boost::fast_pool_allocator<T, boost::default_user_allocator_new_delete,
                               boost::details::pool::default_mutex, 1024, 2048>;
}

template <typename AddressType>
struct RangeSet<AddressType>::RangeSetImpl {
    // Sorted, disjoint, non-adjacent right-open intervals [lo, hi):
    //   lo < hi, and m_intervals[i].hi < m_intervals[i + 1].lo.
    // Replaces boost::icl::interval_set (red-black tree + global pool mutex)
    // with a cache-friendly contiguous vector and O(1) bounding-box rejection.
    struct Interval {
        AddressType lo;
        AddressType hi;
    };

    RangeSetImpl() = default;
    ~RangeSetImpl() = default;

    void Add(AddressType base_address, size_t size) {
        if (size == 0) {
            return;
        }
        const AddressType hi = base_address + static_cast<AddressType>(size);
        if (hi <= base_address) {
            return;
        }
        const AddressType lo = base_address;
        if (m_intervals.empty()) {
            m_intervals.push_back(Interval{lo, hi});
            return;
        }
        // Fast path: tail append or coalesce with last interval.
        Interval& back = m_intervals.back();
        if (lo > back.hi) {
            m_intervals.push_back(Interval{lo, hi});
            return;
        }
        if (lo >= back.lo) {
            if (hi > back.hi) {
                back.hi = hi;
            }
            return;
        }
        // Fast path: prepend strictly before first interval.
        if (hi < m_intervals.front().lo) {
            m_intervals.insert(m_intervals.begin(), Interval{lo, hi});
            return;
        }
        // First interval with iv.hi >= lo (adjacent intervals merge).
        auto it = std::lower_bound(m_intervals.begin(), m_intervals.end(), lo,
                                   [](const Interval& iv, AddressType val) { return iv.hi < val; });
        if (it == m_intervals.end() || hi < it->lo) {
            m_intervals.insert(it, Interval{lo, hi});
            return;
        }
        // Already completely covered by *it.
        if (lo >= it->lo && hi <= it->hi) {
            return;
        }
        const AddressType new_lo = (std::min)(lo, it->lo);
        AddressType new_hi = (std::max)(hi, it->hi);
        auto merge_end = it + 1;
        while (merge_end != m_intervals.end() && merge_end->lo <= new_hi) {
            if (merge_end->hi > new_hi) {
                new_hi = merge_end->hi;
            }
            ++merge_end;
        }
        it->lo = new_lo;
        it->hi = new_hi;
        if (merge_end != it + 1) {
            m_intervals.erase(it + 1, merge_end);
        }
    }

    void Subtract(AddressType base_address, size_t size) {
        if (m_intervals.empty() || size == 0) {
            return;
        }
        const AddressType hi = base_address + static_cast<AddressType>(size);
        if (hi <= base_address) {
            return;
        }
        const AddressType lo = base_address;
        // O(1) bounding-box fast reject.
        if (hi <= m_intervals.front().lo || lo >= m_intervals.back().hi) {
            return;
        }
        // First interval with iv.hi > lo (touching endpoints do not overlap).
        auto it = std::lower_bound(m_intervals.begin(), m_intervals.end(), lo,
                                   [](const Interval& iv, AddressType val) { return iv.hi <= val; });
        if (it == m_intervals.end() || it->lo >= hi) {
            return;
        }
        // Split a single interval in two.
        if (it->lo < lo && it->hi > hi) {
            const AddressType old_hi = it->hi;
            it->hi = lo;
            m_intervals.insert(it + 1, Interval{hi, old_hi});
            return;
        }
        if (it->lo < lo) {
            it->hi = lo;
            ++it;
        }
        auto erase_begin = it;
        while (it != m_intervals.end() && it->hi <= hi) {
            ++it;
        }
        if (it != m_intervals.end() && it->lo < hi) {
            it->lo = hi;
        }
        if (erase_begin != it) {
            m_intervals.erase(erase_begin, it);
        }
    }

    bool Intersects(AddressType base_address, size_t size) const {
        if (m_intervals.empty() || size == 0) {
            return false;
        }
        const AddressType hi = base_address + static_cast<AddressType>(size);
        if (hi <= base_address) {
            return false;
        }
        if (hi <= m_intervals.front().lo || base_address >= m_intervals.back().hi) {
            return false;
        }
        if (m_intervals.size() == 1) {
            return true;
        }
        const auto it =
            std::lower_bound(m_intervals.begin(), m_intervals.end(), base_address,
                             [](const Interval& iv, AddressType val) { return iv.hi <= val; });
        return it != m_intervals.end() && it->lo < hi;
    }

    template <typename Func>
    void ForEach(Func&& func) const {
        for (const Interval& iv : m_intervals) {
            func(iv.lo, iv.hi);
        }
    }

    template <typename Func>
    void ForEachInRange(AddressType base_addr, size_t size, Func&& func) const {
        if (m_intervals.empty() || size == 0) {
            return;
        }
        const AddressType start_address = base_addr;
        const AddressType end_address = start_address + static_cast<AddressType>(size);
        if (end_address <= start_address) {
            return;
        }
        if (end_address <= m_intervals.front().lo || start_address >= m_intervals.back().hi) {
            return;
        }
        auto it =
            std::lower_bound(m_intervals.begin(), m_intervals.end(), start_address,
                             [](const Interval& iv, AddressType val) { return iv.hi <= val; });
        for (; it != m_intervals.end() && it->lo < end_address; ++it) {
            const AddressType inter_addr = (std::max)(it->lo, start_address);
            const AddressType inter_addr_end = (std::min)(it->hi, end_address);
            func(inter_addr, inter_addr_end);
        }
    }

    std::vector<Interval> m_intervals;
};

template <typename AddressType>
struct OverlapRangeSet<AddressType>::OverlapRangeSetImpl {
    using IntervalSet = boost::icl::split_interval_map<
        AddressType, s32, boost::icl::partial_enricher, std::less, boost::icl::inplace_plus,
        boost::icl::inter_section,
        ICL_INTERVAL_INSTANCE(ICL_INTERVAL_DEFAULT, AddressType, std::less), RangeSetsAllocator>;
    using IntervalType = typename IntervalSet::interval_type;

    OverlapRangeSetImpl() = default;
    ~OverlapRangeSetImpl() = default;

    void Add(AddressType base_address, size_t size) {
        AddressType end_address = base_address + static_cast<AddressType>(size);
        IntervalType interval{base_address, end_address};
        m_split_ranges_set += std::make_pair(interval, 1);
    }

    template <bool has_on_delete, typename Func>
    void Subtract(AddressType base_address, size_t size, s32 amount,
                  [[maybe_unused]] Func&& on_delete) {
        if (m_split_ranges_set.empty()) {
            return;
        }
        AddressType end_address = base_address + static_cast<AddressType>(size);
        IntervalType interval{base_address, end_address};
        bool any_removals = false;
        m_split_ranges_set += std::make_pair(interval, -amount);
        do {
            any_removals = false;
            auto it = m_split_ranges_set.lower_bound(interval);
            if (it == m_split_ranges_set.end()) {
                return;
            }
            auto end_it = m_split_ranges_set.upper_bound(interval);
            for (; it != end_it; it++) {
                if (it->second <= 0) {
                    if constexpr (has_on_delete) {
                        if (it->second == 0) {
                            on_delete(it->first.lower(), it->first.upper());
                        }
                    }
                    any_removals = true;
                    m_split_ranges_set.erase(it);
                    break;
                }
            }
        } while (any_removals);
    }

    template <typename Func>
    void ForEach(Func&& func) const {
        if (m_split_ranges_set.empty()) {
            return;
        }
        auto it = m_split_ranges_set.begin();
        auto end_it = m_split_ranges_set.end();
        for (; it != end_it; it++) {
            const AddressType inter_addr_end = it->first.upper();
            const AddressType inter_addr = it->first.lower();
            func(inter_addr, inter_addr_end, it->second);
        }
    }

    template <typename Func>
    void ForEachInRange(AddressType base_address, size_t size, Func&& func) const {
        if (m_split_ranges_set.empty()) {
            return;
        }
        const AddressType start_address = base_address;
        const AddressType end_address = start_address + size;
        const OverlapRangeSetImpl::IntervalType search_interval{start_address, end_address};
        auto it = m_split_ranges_set.lower_bound(search_interval);
        if (it == m_split_ranges_set.end()) {
            return;
        }
        auto end_it = m_split_ranges_set.upper_bound(search_interval);
        for (; it != end_it; it++) {
            auto& inter = it->first;
            AddressType inter_addr_end = inter.upper();
            AddressType inter_addr = inter.lower();
            if (inter_addr_end > end_address) {
                inter_addr_end = end_address;
            }
            if (inter_addr < start_address) {
                inter_addr = start_address;
            }
            func(inter_addr, inter_addr_end, it->second);
        }
    }

    IntervalSet m_split_ranges_set;
};

template <typename AddressType>
RangeSet<AddressType>::RangeSet() {
    m_impl = std::make_unique<RangeSet<AddressType>::RangeSetImpl>();
}

template <typename AddressType>
RangeSet<AddressType>::~RangeSet() = default;

template <typename AddressType>
RangeSet<AddressType>::RangeSet(RangeSet&& other) {
    m_impl = std::make_unique<RangeSet<AddressType>::RangeSetImpl>();
    m_impl->m_intervals = std::move(other.m_impl->m_intervals);
}

template <typename AddressType>
RangeSet<AddressType>& RangeSet<AddressType>::operator=(RangeSet&& other) {
    m_impl->m_intervals = std::move(other.m_impl->m_intervals);
    return *this;
}

template <typename AddressType>
void RangeSet<AddressType>::Add(AddressType base_address, size_t size) {
    m_impl->Add(base_address, size);
}

template <typename AddressType>
void RangeSet<AddressType>::Subtract(AddressType base_address, size_t size) {
    m_impl->Subtract(base_address, size);
}

template <typename AddressType>
void RangeSet<AddressType>::Clear() {
    m_impl->m_intervals.clear();
}

template <typename AddressType>
bool RangeSet<AddressType>::Empty() const {
    return m_impl->m_intervals.empty();
}

template <typename AddressType>
size_t RangeSet<AddressType>::IntervalCount() const {
    return m_impl->m_intervals.size();
}

template <typename AddressType>
bool RangeSet<AddressType>::Intersects(AddressType base_address, size_t size) const {
    return m_impl->Intersects(base_address, size);
}

template <typename AddressType>
template <typename Func>
void RangeSet<AddressType>::ForEach(Func&& func) const {
    m_impl->ForEach(std::move(func));
}

template <typename AddressType>
template <typename Func>
void RangeSet<AddressType>::ForEachInRange(AddressType base_address, size_t size,
                                           Func&& func) const {
    m_impl->ForEachInRange(base_address, size, std::move(func));
}

template <typename AddressType>
OverlapRangeSet<AddressType>::OverlapRangeSet() {
    m_impl = std::make_unique<OverlapRangeSet<AddressType>::OverlapRangeSetImpl>();
}

template <typename AddressType>
OverlapRangeSet<AddressType>::~OverlapRangeSet() = default;

template <typename AddressType>
OverlapRangeSet<AddressType>::OverlapRangeSet(OverlapRangeSet&& other) {
    m_impl = std::make_unique<OverlapRangeSet<AddressType>::OverlapRangeSetImpl>();
    m_impl->m_split_ranges_set = std::move(other.m_impl->m_split_ranges_set);
}

template <typename AddressType>
OverlapRangeSet<AddressType>& OverlapRangeSet<AddressType>::operator=(OverlapRangeSet&& other) {
    m_impl->m_split_ranges_set = std::move(other.m_impl->m_split_ranges_set);
    return *this;
}

template <typename AddressType>
void OverlapRangeSet<AddressType>::Add(AddressType base_address, size_t size) {
    m_impl->Add(base_address, size);
}

template <typename AddressType>
void OverlapRangeSet<AddressType>::Subtract(AddressType base_address, size_t size) {
    m_impl->template Subtract<false>(base_address, size, 1, [](AddressType, AddressType) {});
}

template <typename AddressType>
template <typename Func>
void OverlapRangeSet<AddressType>::Subtract(AddressType base_address, size_t size,
                                            Func&& on_delete) {
    m_impl->template Subtract<true, Func>(base_address, size, 1, std::move(on_delete));
}

template <typename AddressType>
void OverlapRangeSet<AddressType>::DeleteAll(AddressType base_address, size_t size) {
    m_impl->template Subtract<false>(base_address, size, (std::numeric_limits<s32>::max)(),
                                     [](AddressType, AddressType) {});
}

template <typename AddressType>
void OverlapRangeSet<AddressType>::Clear() {
    m_impl->m_split_ranges_set.clear();
}

template <typename AddressType>
bool OverlapRangeSet<AddressType>::Empty() const {
    return m_impl->m_split_ranges_set.empty();
}

template <typename AddressType>
template <typename Func>
void OverlapRangeSet<AddressType>::ForEach(Func&& func) const {
    m_impl->ForEach(func);
}

template <typename AddressType>
template <typename Func>
void OverlapRangeSet<AddressType>::ForEachInRange(AddressType base_address, size_t size,
                                                  Func&& func) const {
    m_impl->ForEachInRange(base_address, size, std::move(func));
}

} // namespace Common
