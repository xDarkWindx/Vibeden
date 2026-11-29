// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// EDEN_REPORT_VERSION_READ=1 (experiment, off by default; docs/critical-path-study.md 10.91 item 1): a macro's exact read
// of a counter report goes on without catching the render thread up when the version of the report it needs has landed
// in guest memory. E stamps each report it posts with a version and keeps, per 16-byte granule, the last version posted
// there; the thread that writes the report's value into guest memory (query_cache.h FinishCounterReport: R for a report
// final at creation, the fencing thread for a deferred one) raises the granule's published version after the write.
// Versions are global and increase, so a late landing of an older report never makes a newer one look landed. A report
// E cannot stamp (not 16-byte aligned, run outside a posted packet, a WFI range) forgets its granules, with the reason:
// the read is exact and counted by that reason.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace VideoCommon::ReportVersions {

[[nodiscard]] inline bool Enabled() {
    static const bool on = [] {
        const char* const value = std::getenv("EDEN_REPORT_VERSION_READ");
        return value != nullptr && value[0] == '1';
    }();
    return on;
}

/// The version the calling thread's report carries while a posted report plays (RunCarried); 0: untracked.
inline thread_local std::uint32_t playing{};
class PlayingScope {
public:
    explicit PlayingScope(std::uint32_t version) noexcept : saved{playing} {
        playing = version;
    }
    ~PlayingScope() {
        playing = saved;
    }
    PlayingScope(const PlayingScope&) = delete;
    PlayingScope& operator=(const PlayingScope&) = delete;

private:
    std::uint32_t saved;
};

/// Serial comparison: whether `a` is at or after `b` (versions wrap after 2^32 posts, ~20 h at 60,000/s; an alias needs
/// a granule left untouched for 2^31 posts, declared).
[[nodiscard]] constexpr bool AtOrAfter(std::uint32_t a, std::uint32_t b) noexcept {
    return static_cast<std::int32_t>(a - b) >= 0;
}

class Table {
public:
    // 10.101: at 4096 slots 96% of the untracked exact reads found the slot holding another granule's stamp (hypothesis: the
    // reports of about one frame overwrite the table before the macro reads them); 65536 slots, about 2.6 MiB.
    static constexpr std::size_t Slots = 65536;
    static constexpr std::uint64_t Granule = 16;
    static constexpr std::uint64_t NoTag = ~std::uint64_t{0};

    enum class State : std::uint8_t { Landed, Pending, Untracked };
    /// Why a lookup is Untracked (docs/critical-path-study.md 10.98): the reason of the granule's last Forget, or the
    /// range's shape. Evicted: the slot holds another granule's stamp (Slots, hashed); NeverStamped: the slot is empty or
    /// was last forgotten for another granule (docs/critical-path-study.md 10.100).
    enum class Why : std::uint8_t { Misaligned, OutsidePacket, Wfi, TooManyGranules, NeverStamped, Evicted, Other, Count };
    struct Lookup {
        State state{State::Untracked};
        Why why{Why::Other};       ///< Untracked only
        std::uint32_t version{};   ///< the newest version still pending in the range (Pending)
        std::uint64_t posted_at{}; ///< the packet number posted when that version was accepted (Pending)
    };

    /// E: a report of `width` bytes at `address` accepted for a posted packet, with `posted_number` the last packet posted
    /// then. Returns its version (0: untracked, its granules forgotten).
    std::uint32_t NotePosted(std::uint64_t address, std::uint64_t width, std::uint64_t posted_number) noexcept {
        if (address % Granule != 0 || width > Granule) {
            Forget(address, width, Why::Misaligned);
            return 0;
        }
        if (++next == 0) {
            ++next;
        }
        Slot& slot = slots[Index(address)];
        slot.tag = address;
        slot.forgotten = NoTag;
        slot.posted = next;
        slot.posted_at = posted_number;
        return next;
    }
    /// E: bytes a report or another GPU write E cannot stamp may change.
    /// `why` is kept per granule for the Untracked split; a range of every slot keeps it only for the tagged ones.
    void Forget(std::uint64_t address, std::uint64_t size, Why why) noexcept {
        const std::uint64_t first = address / Granule;
        const std::uint64_t last = (address + (size == 0 ? 1 : size) - 1) / Granule;
        if (last - first >= Slots) {
            for (Slot& slot : slots) {
                if (slot.tag != NoTag) {
                    slot.forgotten = slot.tag;
                    slot.why = why;
                }
                slot.tag = NoTag;
            }
            return;
        }
        for (std::uint64_t g = first; g <= last; ++g) {
            Slot& slot = slots[Index(g * Granule)];
            if (slot.tag == g * Granule) {
                slot.tag = NoTag;
            }
            // Also for a granule never stamped: the read learns who wrote there last without a version.
            if (slot.tag == NoTag) {
                slot.forgotten = g * Granule;
                slot.why = why;
            }
        }
    }
    /// E: the state of every granule of [address, address + size). Untracked when one is not a stamped report's.
    [[nodiscard]] Lookup Find(std::uint64_t address, std::uint64_t size) const noexcept {
        Lookup out;
        out.state = State::Landed;
        const std::uint64_t first = address / Granule;
        const std::uint64_t last = (address + size - 1) / Granule;
        if (size == 0) {
            return {};
        }
        if (last - first >= 4) {
            return Untracked(Why::TooManyGranules);
        }
        for (std::uint64_t g = first; g <= last; ++g) {
            const Slot& slot = slots[Index(g * Granule)];
            if (slot.tag != g * Granule) {
                return Untracked(slot.forgotten == g * Granule ? slot.why
                                 : slot.tag != NoTag ? Why::Evicted
                                                     : Why::NeverStamped);
            }
            // Acquire: the guest bytes written before the publication are visible to the read that follows.
            if (AtOrAfter(slot.published.load(std::memory_order_acquire), slot.posted)) {
                continue;
            }
            if (out.state != State::Pending || AtOrAfter(slot.posted, out.version)) {
                out.version = slot.posted;
                out.posted_at = slot.posted_at;
            }
            out.state = State::Pending;
        }
        return out;
    }
    /// Any thread, after the value of the report stamped `version` was written at `address`.
    void Publish(std::uint64_t address, std::uint32_t version) noexcept {
        if (version == 0) {
            return;
        }
        std::atomic<std::uint32_t>& published = slots[Index(address)].published;
        std::uint32_t current = published.load(std::memory_order_relaxed);
        while (!AtOrAfter(current, version) &&
               !published.compare_exchange_weak(current, version, std::memory_order_release,
                                                std::memory_order_relaxed)) {
        }
    }

private:
    struct Slot {
        std::uint64_t tag{NoTag};       ///< E only
        std::uint64_t forgotten{NoTag}; ///< E only: the granule the last Forget here was for
        std::uint64_t posted_at{};      ///< E only
        std::uint32_t posted{};         ///< E only
        Why why{Why::Other};            ///< E only: that Forget's reason
        std::atomic<std::uint32_t> published{};
    };
    [[nodiscard]] static Lookup Untracked(Why why) noexcept {
        Lookup out;
        out.why = why;
        return out;
    }
    [[nodiscard]] static std::size_t Index(std::uint64_t address) noexcept {
        const std::uint64_t g = address / Granule;
        return static_cast<std::size_t>((g ^ (g >> 16)) & (Slots - 1));
    }
    std::array<Slot, Slots> slots{};
    std::uint32_t next{}; ///< E only
};

[[nodiscard]] inline Table& Session() {
    static Table table;
    return table;
}

/// Window counts for the "Render thread" line (only with BackStats::Enabled()).
enum class Fallback : std::uint8_t { Unsafe, Untracked, NotLanded, Count };
struct Counters {
    std::atomic<std::uint64_t> direct{};        ///< the needed version had landed: no wait
    std::atomic<std::uint64_t> packet_waits{};  ///< waited for the report's packet only, then landed
    std::atomic<std::uint64_t> packet_wait_ticks{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Fallback::Count)> fallbacks{};
    /// Fallback::Untracked split by Table::Why (the sum is fallbacks[Untracked]).
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Table::Why::Count)> untracked{};
};
inline Counters counters;

/// The segment of the "Render thread" line (empty with the key off); takes the window's counts.
[[nodiscard]] inline std::string TakeLine(double seconds, double ticks_per_us) {
    if (!Enabled()) {
        return {};
    }
    const auto take = [](std::atomic<std::uint64_t>& counter) { return counter.exchange(0, std::memory_order_relaxed); };
    const auto per_second = [seconds](std::uint64_t value) {
        return std::to_string(seconds > 0.0 ? static_cast<std::uint64_t>(static_cast<double>(value) / seconds + 0.5) : 0) +
               "/s";
    };
    const std::uint64_t direct = take(counters.direct);
    const std::uint64_t waits = take(counters.packet_waits);
    const std::uint64_t wait_ticks = take(counters.packet_wait_ticks);
    const std::uint64_t unsafe = take(counters.fallbacks[static_cast<std::size_t>(Fallback::Unsafe)]);
    const std::uint64_t untracked = take(counters.fallbacks[static_cast<std::size_t>(Fallback::Untracked)]);
    std::string why;
    static constexpr std::array<const char*, static_cast<std::size_t>(Table::Why::Count)> why_names{
        "misaligned ", "outside a posted packet ", "WFI ", "more than 4 granules ", "never stamped ", "evicted by another granule ",
        "other "};
    for (std::size_t i = 0; i < why_names.size(); ++i) {
        why += (i == 0 ? "" : ", ") + std::string{why_names[i]} + per_second(take(counters.untracked[i]));
    }
    const std::uint64_t not_landed = take(counters.fallbacks[static_cast<std::size_t>(Fallback::NotLanded)]);
    const double wait_ms = ticks_per_us > 0.0 && seconds > 0.0
                               ? static_cast<double>(wait_ticks) / ticks_per_us / 1000.0 / seconds
                               : 0.0;
    return "; report_version_read: direct (version landed) " + per_second(direct) + ", packet-only waits " +
           per_second(waits) + " (wait " + std::to_string(static_cast<std::uint64_t>(wait_ms * 10.0 + 0.5) / 10) + "." +
           std::to_string(static_cast<std::uint64_t>(wait_ms * 10.0 + 0.5) % 10) +
           " ms/s, failed waits included), exact (others may write " + per_second(unsafe) + ", untracked " +
           per_second(untracked) + " (" + why + "), not landed after its packet " + per_second(not_landed) + ")";
}

} // namespace VideoCommon::ReportVersions
