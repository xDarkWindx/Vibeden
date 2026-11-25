// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <span>
#include <sstream>
#include <string>

// docs/draw-path-plan.md 32.207 (experiment, policy grouped_storage): whether a native draw or dispatch needs the grouped
// storage preparation (BufferCache::PrepareGroupedStorage: groups the overlapping GPU ranges, queries each group's device
// segments, checks writable aliasing across groups and resolves the buffers), or whether every enabled storage binding
// resolves the same way one by one (BufferCache::ResolveStorageBinding, with its memo). Our own design; no reference has
// this cut. The per-binding resolution gives what the preparation gives when each group is one device-contiguous range
// (the preparation then calls FindBuffer(device_addr, size) for each member, as the per-binding path does) and no group
// can alias another (the preparation would throw). Decided conservatively, so any doubt takes the preparation:
//  - a null binding (GPU address or size 0) is left out of the groups by the preparation; it must also have device
//    address 0, or the per-binding FindBuffer could find a buffer where the preparation leaves none; and a binding
//    that is not null must have a device address (the preparation's device query refuses 0);
//  - every other binding is device-contiguous over its whole GPU range (the caller asks the page table, kept per position
//    by ContiguityMemo below) and its end does not overflow;
//  - no two bindings overlap in GPU addresses unless they are the same range (same GPU address, size and device address:
//    their group is that one range); a partial overlap could make a group whose union the caller never checked;
//  - no two bindings that are not the same range overlap in device addresses (two GPU views of one memory: the
//    preparation checks it per group and may throw).
// Pure: no buffer cache, no page table.
namespace VideoCommon::GroupedStorageGate {

/// The policy's modes, in the order of Core::Policy::GroupedStorage.
enum class Mode : std::uint8_t { Always = 0, Needed = 1, Verify = 2 };

[[nodiscard]] constexpr const char* ModeName(Mode mode) noexcept {
    return mode == Mode::Needed ? "needed" : mode == Mode::Verify ? "verify" : "always";
}

/// The decision for one draw or dispatch: Skip (resolve one by one) or why the preparation runs.
enum class Verdict : std::uint8_t {
    Skip,
    OddNull,       ///< a binding is null in its GPU range and not in its device address, or the other way
    Overflow,      ///< a binding's GPU end overflows
    NotContiguous, ///< a binding is not one device-contiguous range
    GpuOverlap,    ///< two different bindings overlap in GPU addresses
    DeviceAlias,   ///< two different bindings overlap in device addresses
    TooMany,       ///< more non-null bindings than the pairwise check takes
    Count,
};

[[nodiscard]] constexpr const char* Name(Verdict verdict) noexcept {
    switch (verdict) {
    case Verdict::Skip:
        return "skip";
    case Verdict::OddNull:
        return "odd null";
    case Verdict::Overflow:
        return "overflow";
    case Verdict::NotContiguous:
        return "not contiguous";
    case Verdict::GpuOverlap:
        return "GPU overlap";
    case Verdict::DeviceAlias:
        return "device alias";
    case Verdict::TooMany:
        return "too many";
    case Verdict::Count:
        break;
    }
    return "unknown";
}

/// One enabled storage binding as the gate sees it. `contiguous`: the caller's answer for the whole GPU range.
struct Range {
    std::uint64_t gpu_addr{};
    std::uint64_t device_addr{};
    std::uint32_t size{};
    bool contiguous{};
};

/// The pairwise check is quadratic; past this many non-null bindings the preparation runs (counted).
inline constexpr std::size_t MaxChecked = 32;

[[nodiscard]] constexpr bool IsNull(const Range& range) noexcept {
    return range.gpu_addr == 0 || range.size == 0;
}

[[nodiscard]] constexpr bool Overlap(std::uint64_t a, std::uint64_t a_size, std::uint64_t b, std::uint64_t b_size) noexcept {
    return a < b + b_size && b < a + a_size;
}

[[nodiscard]] constexpr Verdict Decide(std::span<const Range> ranges) noexcept {
    std::size_t checked = 0;
    for (const Range& range : ranges) {
        if (IsNull(range)) {
            if (range.device_addr != 0) {
                return Verdict::OddNull;
            }
            continue;
        }
        if (range.device_addr == 0) {
            return Verdict::OddNull; // the preparation's device query refuses device address 0 (and throws)
        }
        if (range.gpu_addr > std::numeric_limits<std::uint64_t>::max() - range.size ||
            range.device_addr > std::numeric_limits<std::uint64_t>::max() - range.size) {
            return Verdict::Overflow;
        }
        if (!range.contiguous) {
            return Verdict::NotContiguous;
        }
        ++checked;
    }
    if (checked > MaxChecked) {
        return Verdict::TooMany;
    }
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        const Range& a = ranges[i];
        if (IsNull(a)) {
            continue;
        }
        for (std::size_t j = i + 1; j < ranges.size(); ++j) {
            const Range& b = ranges[j];
            if (IsNull(b)) {
                continue;
            }
            if (a.gpu_addr == b.gpu_addr && a.size == b.size && a.device_addr == b.device_addr) {
                continue; // the same range: one group of one range
            }
            if (Overlap(a.gpu_addr, a.size, b.gpu_addr, b.size)) {
                return Verdict::GpuOverlap;
            }
            if (Overlap(a.device_addr, a.size, b.device_addr, b.size)) {
                return Verdict::DeviceAlias;
            }
        }
    }
    return Verdict::Skip;
}

/// The key of a binding's contiguity answer: the page table it was read from (address space, the mapping generation read
/// before the walk, which a change of the table moves) and the GPU range.
struct ContiguityKey {
    std::uint64_t address_space{};
    std::uint64_t generation{};
    std::uint64_t gpu_addr{};
    std::uint32_t size{};
    bool operator==(const ContiguityKey&) const = default;
};

/// The contiguity answers per binding position (the caller's slot layout: GeometryBindingMemo's storage slots).
template <std::size_t N>
class ContiguityMemo {
public:
    /// The kept answer for `key` at `slot`, or nullptr. A slot out of range never answers.
    [[nodiscard]] const bool* Find(std::size_t slot, const ContiguityKey& key) const noexcept {
        if (slot >= N || !valid[slot] || keys[slot] != key) {
            return nullptr;
        }
        return &answers[slot];
    }
    void Store(std::size_t slot, const ContiguityKey& key, bool contiguous) noexcept {
        if (slot >= N) {
            return;
        }
        keys[slot] = key;
        answers[slot] = contiguous;
        valid[slot] = true;
    }

private:
    std::array<ContiguityKey, N> keys{};
    std::array<bool, N> answers{};
    std::array<bool, N> valid{};
};

/// The counters of the "Grouped storage" line (relaxed; the binding thread writes them, the report takes them).
struct Counters {
    std::atomic<std::uint64_t> skipped_draws{}, skipped_dispatches{}, prepared{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Verdict::Count)> verdicts{};
    std::atomic<std::uint64_t> contiguity_hits{}, contiguity_walks{};
    std::atomic<std::uint64_t> verify_compared{}, verify_not_compared{}, verify_mismatches{};
};
struct Totals {
    std::uint64_t skipped_draws{}, skipped_dispatches{}, prepared{};
    std::array<std::uint64_t, static_cast<std::size_t>(Verdict::Count)> verdicts{};
    std::uint64_t contiguity_hits{}, contiguity_walks{};
    std::uint64_t verify_compared{}, verify_not_compared{}, verify_mismatches{};
};

inline void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value = 1) noexcept {
    counter.fetch_add(value, std::memory_order_relaxed);
}

/// Counts one decision: the verdict, and a skip as a draw or a dispatch (verify counts what needed would have done).
inline void Note(Counters& c, Verdict verdict, bool compute) noexcept {
    Add(c.verdicts[static_cast<std::size_t>(verdict)]);
    if (verdict == Verdict::Skip) {
        Add(compute ? c.skipped_dispatches : c.skipped_draws);
    } else {
        Add(c.prepared);
    }
}

[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    Totals t;
    t.skipped_draws = take(c.skipped_draws);
    t.skipped_dispatches = take(c.skipped_dispatches);
    t.prepared = take(c.prepared);
    for (std::size_t i = 0; i < t.verdicts.size(); ++i) {
        t.verdicts[i] = take(c.verdicts[i]);
    }
    t.contiguity_hits = take(c.contiguity_hits);
    t.contiguity_walks = take(c.contiguity_walks);
    t.verify_compared = take(c.verify_compared);
    t.verify_not_compared = take(c.verify_not_compared);
    t.verify_mismatches = take(c.verify_mismatches);
    return t;
}

/// The line, while the policy is not always. Verify's skips are what needed would have skipped (verify prepares always).
[[nodiscard]] inline std::string Format(const Totals& t, double seconds, Mode mode) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << "Grouped storage (draw-path-plan 32.207): grouped_storage=" << ModeName(mode)
        << (mode == Mode::Verify ? "; would skip" : "; skipped") << " the preparation for draws "
        << rate(t.skipped_draws) << "/s, dispatches " << rate(t.skipped_dispatches) << "/s; prepared "
        << rate(t.prepared) << "/s (";
    bool first = true;
    for (std::size_t i = 1; i < t.verdicts.size(); ++i) {
        out << (first ? "" : ", ") << Name(static_cast<Verdict>(i)) << ' ' << rate(t.verdicts[i]) << "/s";
        first = false;
    }
    out << "); contiguity answers kept " << rate(t.contiguity_hits) << "/s, walked " << rate(t.contiguity_walks)
        << "/s; verify compared " << rate(t.verify_compared) << "/s, not compared (a buffer was deleted) "
        << rate(t.verify_not_compared) << "/s, mismatches (must be 0) " << t.verify_mismatches << " in the window";
    return out.str();
}

} // namespace VideoCommon::GroupedStorageGate
