// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <boost/container/small_vector.hpp>

#include "video_core/map_generation.h"
#include "video_core/session_lifecycle.h"

// docs/draw-path-plan.md 29.4 (PD-2 E4d, render_thread=on): the guest pages the render thread may read ahead of E. Port of the
// stream-write guard of xDarkWindx/xFritchx c36d853 (one_follower_view.cpp GuardStreamWrite, Check::TextureReadAhead), as a
// declared relaxed rule:
//  - E, before a stream write (constant buffer data, inline uploads, DMA, any engine write through the memory manager) while
//    R still has packets to play: a page that holds or ever held an image (MarkImage, set by the texture cache when it
//    registers one), a shader page or a descriptor pool catches R up first (the caller's test of the last two). Any other
//    page is written at once and stamped with the first packet posted after the write (StampWrite).
//  - R, when it registers an image while playing packet p: a page stamped after p was written by E ahead of R's place, and
//    the image takes E's later bytes. That leftover is counted and logged (ReadAhead), not prevented.
// Pure (standard library, video_core/map_generation.h and video_core/session_lifecycle.h only); the tests are
// src/tests/video_core/render_view.cpp ([render-pages]).
namespace VideoCommon::RenderPages {

inline constexpr std::size_t kPageBits = 12;
/// The device address space (host1x/gpu_device_memory_manager.h, device_virtual_bits).
inline constexpr std::size_t kAddressBits = 34;

// docs/critical-path-study.md 10.140 (U2): the per-page records of a packet number (the pending position, the stamp) keep
// its low 32 bits, so a page costs 4 bytes; the number itself is a u64 that passes 2^32 in a long session. A stored value
// is read against a reference packet in serial arithmetic, but with a bounded window instead of the plain signed distance
// (half the u32 space): every value a writer stores is at most Posted() + 1, and E never runs more than the ring's
// capacity ahead of the packet R plays (RenderThread::RingCapacity, checked against this window in vk_rasterizer.cpp), so
// a live value lies at most kSerialWindow after any reference a writer or a reader uses. A value farther "ahead" is a
// dormant page from a past turn of the u32: the signed distance would call it newer for 2^31 packets out of every 2^32
// (a writer then keeps it and drops a newer packet; a reader then waits or counts for nothing), the window only for
// kSerialWindow of them, and then on the side of waiting (declared: a dormant page whose truncated value lands inside the
// window reads as pending until the reference passes it, at most kSerialWindow packets later).
inline constexpr std::uint32_t kSerialWindow = std::uint32_t{1} << 16;

/// What a record stores for `packet`: its low 32 bits, but never 0, which means "no packet" (so a record never written
/// does not read as packet 2^32 * k near each turn). A packet whose bits are 0 is recorded as the next one: one packet
/// longer, on the side of waiting.
[[nodiscard]] constexpr std::uint32_t SerialValue(std::uint64_t packet) noexcept {
    const auto value = static_cast<std::uint32_t>(packet);
    return value != 0 ? value : 1;
}

/// How far the truncated `stored` lies at or after `reference`, within the window. A value before the reference, or out
/// of the window (dormant), or "no packet" (0) answers kSerialWindow + 1.
[[nodiscard]] constexpr std::uint32_t SerialDistance(std::uint32_t stored, std::uint64_t reference) noexcept {
    const std::uint32_t distance = stored - static_cast<std::uint32_t>(reference);
    return stored != 0 && distance <= kSerialWindow ? distance : kSerialWindow + 1;
}

/// The serial maximum: `slot` takes `packet` (SerialValue) unless it already holds that packet or a later one (within the
/// window).
/// Relaxed: the value is published to other threads by the post that follows it (the channel's release of the packet
/// number), as the sticky marks are. Returns whether it stored.
inline bool RaiseSerial(std::atomic<std::uint32_t>& slot, std::uint64_t packet) noexcept {
    const std::uint32_t value = SerialValue(packet);
    std::uint32_t seen = slot.load(std::memory_order_relaxed);
    while (SerialDistance(seen, packet) > kSerialWindow) {
        if (slot.compare_exchange_weak(seen, value, std::memory_order_relaxed)) {
            return true;
        }
    }
    return false;
}

class Marks {
public:
    explicit Marks(std::size_t address_bits = kAddressBits)
        : pages{std::size_t{1} << (address_bits - kPageBits)}, image_words(pages / 64 + 1), pool_words(pages / 64 + 1),
          query_words(pages / 64 + 1), render_target_words(pages / 64 + 1), stamps(pages) {}

    /// R (the texture cache, under its lock): the pages of an image registered at [address, address + size).
    void MarkImage(std::uint64_t address, std::uint64_t size) {
        ForEachPage(address, size, [&](std::size_t page) {
            const std::uint64_t bit = std::uint64_t{1} << (page % 64);
            auto& word = image_words[page / 64];
            if ((word.load(std::memory_order_relaxed) & bit) == 0) {
                word.fetch_or(bit, std::memory_order_relaxed);
            }
            return false;
        });
    }
    /// E: whether a page of the range holds or ever held an image.
    [[nodiscard]] bool AnyImage(std::uint64_t address, std::uint64_t size) const {
        return ForEachPage(address, size, [&](std::size_t page) {
            return ((image_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;
        });
    }
    /// E, at a post (PD2-E4-B5): the device pages of a descriptor pool (TIC or TSC) a posted draw's texture side reads.
    /// Sticky, by device page (an alias of the same page is the same page).
    void MarkPool(std::uint64_t address, std::uint64_t size) {
        ForEachPage(address, size, [&](std::size_t page) {
            const std::uint64_t bit = std::uint64_t{1} << (page % 64);
            auto& word = pool_words[page / 64];
            if ((word.load(std::memory_order_relaxed) & bit) == 0) {
                word.fetch_or(bit, std::memory_order_relaxed);
            }
            return false;
        });
    }
    /// E: whether a page of the range holds or held a descriptor pool of a posted draw.
    [[nodiscard]] bool AnyPool(std::uint64_t address, std::uint64_t size) const {
        return ForEachPage(address, size, [&](std::size_t page) {
            return ((pool_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;
        });
    }
    /// PD2-E5-B1 (docs/draw-path-plan.md 32.3), E at a post: the words a posted counter report registers and writes when R
    /// plays it. Sticky, by device page: E's later write there catches R up first, so the report is registered (and the
    /// write invalidates it) before the write lands, never after.
    void MarkQuery(std::uint64_t address, std::uint64_t size) {
        ForEachPage(address, size, [&](std::size_t page) {
            const std::uint64_t bit = std::uint64_t{1} << (page % 64);
            auto& word = query_words[page / 64];
            if ((word.load(std::memory_order_relaxed) & bit) == 0) {
                word.fetch_or(bit, std::memory_order_relaxed);
            }
            return false;
        });
    }
    /// E: whether a page of the range holds or held a posted counter report.
    [[nodiscard]] bool AnyQuery(std::uint64_t address, std::uint64_t size) const {
        return ForEachPage(address, size, [&](std::size_t page) {
            return ((query_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;
        });
    }
    /// PD2-E5-M1 (docs/draw-path-plan.md 32.20 item 3, 32.22), E at a post with macro_query_reads=stale: the device pages
    /// of a render target (color or zeta) a posted draw or clear writes. Sticky, by device page, so a page that ever held
    /// one always asks R to be caught up before a macro reads it stale (32.21 M1-D2).
    void MarkRenderTarget(std::uint64_t address, std::uint64_t size) {
        ForEachPage(address, size, [&](std::size_t page) {
            const std::uint64_t bit = std::uint64_t{1} << (page % 64);
            auto& word = render_target_words[page / 64];
            if ((word.load(std::memory_order_relaxed) & bit) == 0) {
                word.fetch_or(bit, std::memory_order_relaxed);
            }
            return false;
        });
    }
    /// E: whether a page of the range holds or held a render target of a posted draw or clear.
    [[nodiscard]] bool AnyRenderTarget(std::uint64_t address, std::uint64_t size) const {
        return ForEachPage(address, size, [&](std::size_t page) {
            return ((render_target_words[page / 64].load(std::memory_order_relaxed) >> (page % 64)) & 1) != 0;
        });
    }
    /// E, the stream-write guard: whether R may still read or write the range for a packet already posted (an image, a
    /// descriptor pool, a counter report). The shader pages are the pipeline cache's (asked apart).
    [[nodiscard]] bool AnyPostedUse(std::uint64_t address, std::uint64_t size) const {
        return ForEachPage(address, size, [&](std::size_t page) {
            const std::size_t w = page / 64;
            const std::uint64_t bit = std::uint64_t{1} << (page % 64);
            const std::uint64_t combined = image_words[w].load(std::memory_order_relaxed) |
                                           pool_words[w].load(std::memory_order_relaxed) |
                                           query_words[w].load(std::memory_order_relaxed);
            return (combined & bit) != 0;
        });
    }
    /// E: whether any sticky mark (image, descriptor pool, query report, or render target) covers a page of the range.
    [[nodiscard]] bool AnyMark(std::uint64_t address, std::uint64_t size) const {
        return ForEachPage(address, size, [&](std::size_t page) {
            const std::size_t w = page / 64;
            const std::uint64_t bit = std::uint64_t{1} << (page % 64);
            const std::uint64_t combined = image_words[w].load(std::memory_order_relaxed) |
                                           pool_words[w].load(std::memory_order_relaxed) |
                                           query_words[w].load(std::memory_order_relaxed) |
                                           render_target_words[w].load(std::memory_order_relaxed);
            return (combined & bit) != 0;
        });
    }
    /// E: the range was written ahead of R; `packet` is the first packet posted after the write. The serial maximum
    /// (10.140 U2): a plain u32 comparison stopped recording once the packet number passed 2^32, and a stamp from
    /// before the turn then read as after every packet.
    void StampWrite(std::uint64_t address, std::uint64_t size, std::uint64_t packet) {
        ForEachPage(address, size, [&](std::size_t page) {
            (void)RaiseSerial(stamps[page], packet);
            return false;
        });
    }
    /// R, playing packet `packet`: whether a page of the range was written by E after that packet was posted. A stamp
    /// is at most Posted() + 1, within the serial window of the packet R plays.
    [[nodiscard]] bool WrittenAfter(std::uint64_t address, std::uint64_t size, std::uint64_t packet) const {
        return ForEachPage(address, size, [&](std::size_t page) {
            const std::uint32_t distance = SerialDistance(stamps[page].load(std::memory_order_relaxed), packet);
            return distance != 0 && distance <= kSerialWindow;
        });
    }

private:
    /// Calls `visit(page)` for each page of the range until it returns true; returns whether it did. Out of the space: none.
    template <class Visit>
    bool ForEachPage(std::uint64_t address, std::uint64_t size, Visit&& visit) const {
        if (size == 0) {
            return false;
        }
        const std::uint64_t first = address >> kPageBits;
        const std::uint64_t last = (address + size - 1) >> kPageBits;
        for (std::uint64_t page = first; page <= last && page < pages; ++page) {
            if (visit(static_cast<std::size_t>(page))) {
                return true;
            }
        }
        return false;
    }

    std::size_t pages;
    mutable std::vector<std::atomic<std::uint64_t>> image_words;
    std::vector<std::atomic<std::uint64_t>> pool_words;
    std::vector<std::atomic<std::uint64_t>> query_words;
    std::vector<std::atomic<std::uint64_t>> render_target_words;
    std::vector<std::atomic<std::uint32_t>> stamps;
};

/// PD2-E4-B5: the translation that decided the guard (the pools' refresh and the write's page lookup) is the one of
/// mapping generation `before` only if `after`, read after the lookup, is the same and names no change in progress (the
/// producer's rule, MapGeneration::Stable). Otherwise E catches the render thread up before the write. A remap that
/// starts after the second read is the declared leftover PD2-E4-D3.
[[nodiscard]] constexpr bool GuardStable(std::uint64_t before, std::uint64_t after) noexcept {
    return before == after && MapGeneration::Stable(before);
}

/// PD2-E5-G1: whether E's stream-write guard must still ask the pipeline cache about the write's pages. A page whose
/// quiet bit is set holds no shader entry (docs/draw-path-plan.md 20.1), unless an entry waits for its removal: the
/// bits cannot see those. Without the quiet map (`all_quiet` false) the cache is asked, as before.
[[nodiscard]] constexpr bool NeedShaderPageCheck(bool all_quiet, bool has_pending_removals) noexcept {
    return !all_quiet || has_pending_removals;
}

/// PD2-RT-MEMO (docs/draw-path-plan.md 32.65 2.3, BC1-D6): the render target ranges E already translated and marked in the
/// current mapping generation. The marks are sticky, so a (memory ID, GPU address, size) tuple marked in generation g needs no
/// second GetSubmappedRange and MarkRenderTarget until the generation moves: Prepare drops every entry then. Direct mapped,
/// 64 entries; an entry with size 0 is empty. Translation and live coverage have separate lifetimes. E's only.
class MarkedRangeCache {
public:
    struct DeviceRange {
        std::uint64_t address;
        std::uint64_t size;
    };
    struct Surface {
        boost::container::small_vector<DeviceRange, 4> ranges;
        bool confirmed{};
        std::uint64_t confirmed_epoch{};
    };
    static constexpr std::size_t MaxSegments = 256;

    static constexpr std::size_t kSets = 64;
    static constexpr std::size_t kWays = 2;
    static constexpr std::size_t kSlots = kSets * kWays;
    enum class LookupOutcome : std::uint8_t {
        Hit,           ///< this tuple was inserted in this generation
        MissCold,      ///< its slot is empty
        MissCollision, ///< its slot holds another tuple
    };

    /// Only mapping changes invalidate translations. The ledger's retire epoch controls coverage inside each entry.
    [[nodiscard]] bool Prepare(std::uint64_t generation) noexcept {
        if (generation == current_generation) {
            return false;
        }
        entries = {};
        current_generation = generation;
        return true;
    }
    [[nodiscard]] LookupOutcome Lookup(std::uint64_t memory_id, std::uint64_t gpu_addr, std::uint64_t size) const noexcept {
        const std::size_t base = SetOf(memory_id, gpu_addr, size) * kWays;
        const Entry& e0 = entries[base];
        const Entry& e1 = entries[base + 1];
        if ((e0.size != 0 && e0.memory_id == memory_id && e0.gpu_addr == gpu_addr && e0.size == size) ||
            (e1.size != 0 && e1.memory_id == memory_id && e1.gpu_addr == gpu_addr && e1.size == size)) {
            return LookupOutcome::Hit;
        }
        return (e0.size == 0 || e1.size == 0) ? LookupOutcome::MissCold : LookupOutcome::MissCollision;
    }
    [[nodiscard]] Surface* Find(std::uint64_t memory_id, std::uint64_t gpu_addr, std::uint64_t size) noexcept {
        if (size == 0) {
            return nullptr;
        }
        const std::size_t base = SetOf(memory_id, gpu_addr, size) * kWays;
        Entry& e0 = entries[base];
        if (e0.memory_id == memory_id && e0.gpu_addr == gpu_addr && e0.size == size) [[likely]] {
            return &e0.surface;
        }
        Entry& e1 = entries[base + 1];
        if (e1.memory_id == memory_id && e1.gpu_addr == gpu_addr && e1.size == size) {
            std::swap(e0, e1);
            return &e0.surface;
        }
        return nullptr;
    }
    void InsertSurface(std::uint64_t memory_id, std::uint64_t gpu_addr, std::uint64_t size, Surface&& surface) {
        if (size == 0) {
            return;
        }
        const std::size_t base = SetOf(memory_id, gpu_addr, size) * kWays;
        Entry& e0 = entries[base];
        Entry& e1 = entries[base + 1];
        if (e0.size == 0 || (e0.memory_id == memory_id && e0.gpu_addr == gpu_addr && e0.size == size)) {
            e0 = Entry{memory_id, gpu_addr, size, std::move(surface)};
            return;
        }
        e1 = std::move(e0);
        e0 = Entry{memory_id, gpu_addr, size, std::move(surface)};
    }
    void Insert(std::uint64_t memory_id, std::uint64_t gpu_addr, std::uint64_t size) noexcept {
        if (size == 0) {
            return;
        }
        const std::size_t base = SetOf(memory_id, gpu_addr, size) * kWays;
        Entry& e0 = entries[base];
        Entry& e1 = entries[base + 1];
        if (e0.size == 0 || (e0.memory_id == memory_id && e0.gpu_addr == gpu_addr && e0.size == size)) {
            e0 = Entry{memory_id, gpu_addr, size};
            return;
        }
        e1 = std::move(e0);
        e0 = Entry{memory_id, gpu_addr, size};
    }
    struct Range {
        std::uint64_t gpu_addr{};
        std::uint64_t size{};
    };
    /// The ranges one marking named in full, inserted only when it named every page (`certain`) and the mapping generation
    /// read after the translations (`after`) is the one before them and names no change in progress (GuardStable): an
    /// uncertain or unstable marking inserts nothing, so a later one translates again.
    void InsertStable(std::uint64_t memory_id, const Range* ranges, std::size_t count, bool certain, std::uint64_t before,
                      std::uint64_t after) noexcept {
        if (!certain || !GuardStable(before, after)) {
            return;
        }
        for (std::size_t i = 0; i < count; ++i) {
            Insert(memory_id, ranges[i].gpu_addr, ranges[i].size);
        }
    }

private:
    struct Entry {
        std::uint64_t memory_id{};
        std::uint64_t gpu_addr{};
        std::uint64_t size{};
        Surface surface{};
    };
    [[nodiscard]] static std::size_t SetOf(std::uint64_t memory_id, std::uint64_t gpu_addr, std::uint64_t size) noexcept {
        std::uint64_t hash = memory_id;
        hash = hash * 0x9E3779B97F4A7C15ull + (gpu_addr >> 8);
        hash = hash * 0x9E3779B97F4A7C15ull + (size >> 4);
        hash ^= hash >> 29;
        return static_cast<std::size_t>(hash * 0xBF58476D1CE4E5B9ull >> 58) % kSets; // the top 6 bits
    }
    std::array<Entry, kSlots> entries{};
    std::uint64_t current_generation{~std::uint64_t{0}}; ///< none yet
};

/// docs/critical-path-study.md 10.153 U4: the key of E's render target memo (the fast path of NoteRenderTargets, which
/// skips the marking when the targets did not change): the address space, its mapping generation and, under render_marks
/// other than sticky, the page ledger's retire epoch (0 under sticky). A retire moves the epoch before it raises the
/// position and takes the live bit off, so a memo read before that misses at the next post. E's only.
struct MarkingKey {
    bool valid{};
    std::uint64_t memory_id{};
    std::uint64_t generation{};
    std::uint64_t epoch{};

    [[nodiscard]] bool Same(std::uint64_t memory_id_, std::uint64_t generation_, std::uint64_t epoch_) const noexcept {
        return valid && memory_id == memory_id_ && generation == generation_ && epoch == epoch_;
    }
    void Take(std::uint64_t memory_id_, std::uint64_t generation_, std::uint64_t epoch_) noexcept {
        valid = true;
        memory_id = memory_id_;
        generation = generation_;
        epoch = epoch_;
    }
};

// The session's marks: made by the Vulkan rasterizer under render_thread=on and armed in the session's registry
// (SessionLifecycle::Current().Hooks().render_pages), read by the texture cache's registration until shutdown phase 3.
/// The packet the calling thread (R) plays; 0 outside a posted packet (nothing is checked then).
inline thread_local std::uint64_t playing_packet{0};
/// docs/critical-path-study.md 10.147 DC3-B4: R plays a posted dispatch's texture half. An image registered meanwhile was
/// not registered when E posted (the first read of an image, the declared leftover): counted apart, dispatch_images.
inline thread_local bool playing_dispatch{false};

/// E's stream writes (the memory manager calls this before every write it makes): the rasterizer's guard under
/// render_thread=on, armed in the session's registry (null otherwise: one acquire load per write). `memory` is the
/// writing Tegra::MemoryManager.
inline void NoteStreamWrite(void* memory, std::uint64_t gpu_address, std::uint64_t size) {
    const auto& hook = SessionLifecycle::Current().Hooks().stream_write;
    if (const auto function = hook.function.load(std::memory_order_acquire); function != nullptr) [[unlikely]] {
        function(hook.context.load(std::memory_order_relaxed), memory, gpu_address, size);
    }
}

/// Fast path for WriteBlockCachedMemo: passes the already-translated single-page device address so the guard avoids
/// re-translating `gpu_address` via GpuToCpuAddress (~750k calls/s).
inline void NoteStreamWriteDevice(void* memory, std::uint64_t gpu_address, std::uint64_t device_address,
                                  std::uint64_t size) {
    const auto& hooks = SessionLifecycle::Current().Hooks();
    if (const auto function = hooks.stream_write_device.function.load(std::memory_order_acquire);
        function != nullptr) [[likely]] {
        function(hooks.stream_write_device.context.load(std::memory_order_relaxed), memory, gpu_address,
                 device_address, size);
        return;
    }
    NoteStreamWrite(memory, gpu_address, size);
}

/// The counters of the guard and the leftover (relaxed; printed on the "Render thread" line).
struct Counters {
    std::atomic<std::uint64_t> guard_catch_ups{};  ///< stream writes that caught R up first (window)
    std::atomic<std::uint64_t> run_ahead_writes{}; ///< stream writes made while R had packets, stamped (window)
    std::atomic<std::uint64_t> read_ahead{};       ///< images registered over pages written after their packet (process)
    std::atomic<std::uint64_t> pool_unmapped{};    ///< PD2-E4-B5 leftover: pool pages unmapped when marked (process)
    std::atomic<std::uint64_t> pool_evicted{};     ///< PD2-E4-B5 leftover: kept pools dropped past PoolSet::kKept (process)
    std::atomic<std::uint64_t> dispatch_images{};  ///< DC3-B4 leftover: images registered in a posted dispatch (process)
};
inline Counters counters;

/// PD2-E4-B5 (second round): the descriptor pools posted draws read, as E noted them, and the mapping generation their
/// pages were translated in. E alone owns it; other threads only move the memory manager's generation (map, remap,
/// unmap), and E translates every kept pool again when it sees the generation move (at a post and before a guarded
/// write). A remap keeping the kind, the base and the limits changes the device page under the same GPU address: the new
/// page is marked before E's next write is checked. More distinct pools than kept: the oldest is dropped, counted.
///
/// docs/critical-path-study.md 10.153 U4: a kept pool is not marked again at each draw, so its pages keep the pending
/// position of its marking. Each kept pool therefore keeps the device ranges it marked and the last packet that used it
/// (one write per Note), and the position of a range is the maximum of its pages' and of the kept pools that touch it
/// (PendingUpTo). A kept pool that stops guarding ranges (evicted, or translated again after a remap) hands them to the
/// pages' positions first (`release(ranges, last_use)`), so nothing it covered falls out. E's only, written and read.
struct PoolParams {
    std::uint64_t address{};
    std::uint32_t limit{};
    const void* memory{}; ///< the address space (Tegra::MemoryManager) it is translated in
    friend bool operator==(const PoolParams&, const PoolParams&) = default;
};

class PoolSet {
public:
    static constexpr std::size_t kKept = 8;
    /// A device range a kept pool marked.
    struct DeviceRange {
        std::uint64_t address{};
        std::uint64_t size{};
    };
    /// O(1) steady-state touch when caller caches the kept slot indices for the current generation.
    [[nodiscard]] bool FastTouchPair(std::uint64_t generation, std::size_t h_idx, const PoolParams& header,
                                     std::size_t s_idx, const PoolParams& sampler, std::uint64_t packet) noexcept {
        if (generation == marked_generation && h_idx < count && s_idx < count &&
            kept[h_idx].params == header && kept[s_idx].params == sampler) [[likely]] {
            kept[h_idx].last_use = packet;
            kept[s_idx].last_use = packet;
            return true;
        }
        return false;
    }

    /// E, at a post of packet `packet`: `mark(params, ranges)` translates and marks a pool's pages and appends the device
    /// ranges it marked to `ranges` (emptied first by the set); called for a new pool and, when the generation moved, for
    /// every kept one. `release(ranges, last_use)`: the ranges a kept pool stops guarding, with its last use.
    template <class Mark, class Release>
    std::size_t Note(const PoolParams& params, std::uint64_t generation, std::uint64_t packet, Mark&& mark, Release&& release) {
        Refresh(generation, mark, release);
        for (std::size_t i = 0; i < count; ++i) {
            if (kept[i].params == params) {
                kept[i].last_use = packet; // U4: the one write per post
                return i;
            }
        }
        if (count == kKept) {
            ++evicted; // its pages stay marked (sticky) and take its last use; a later remap of it is not followed
            counters.pool_evicted.fetch_add(1, std::memory_order_relaxed);
            release(std::span<const DeviceRange>{kept[0].ranges}, kept[0].last_use);
            Kept oldest = std::move(kept[0]);
            for (std::size_t i = 1; i < kKept; ++i) {
                kept[i - 1] = std::move(kept[i]);
            }
            kept[kKept - 1] = std::move(oldest); // its vector's capacity is reused by the newcomer
            --count;
        }
        const std::size_t idx = count++;
        Kept& entry = kept[idx];
        entry.params = params;
        entry.last_use = packet;
        entry.ranges.clear();
        mark(params, entry.ranges);
        return idx;
    }
    /// E, before a guarded write: every kept pool again when the generation moved, its old ranges released first.
    template <class Mark, class Release>
    void Refresh(std::uint64_t generation, Mark&& mark, Release&& release) {
        if (generation == marked_generation) {
            return;
        }
        marked_generation = generation;
        for (std::size_t i = 0; i < count; ++i) {
            release(std::span<const DeviceRange>{kept[i].ranges}, kept[i].last_use);
            kept[i].ranges.clear();
            mark(kept[i].params, kept[i].ranges);
        }
    }
    /// E: the newest last use after `played` of a kept pool whose marked ranges touch [address, address + size), 0 when
    /// none does.
    [[nodiscard]] std::uint64_t PendingUpTo(std::uint64_t address, std::uint64_t size, std::uint64_t played) const {
        std::uint64_t newest = 0;
        if (size == 0) {
            return newest;
        }
        for (std::size_t i = 0; i < count; ++i) {
            const Kept& entry = kept[i];
            if (entry.last_use <= played || entry.last_use <= newest) {
                continue;
            }
            for (const DeviceRange& range : entry.ranges) {
                if (range.address < address + size && address < range.address + range.size) {
                    newest = entry.last_use;
                    break;
                }
            }
        }
        return newest;
    }
    std::uint64_t evicted{};

private:
    struct Kept {
        PoolParams params{};
        std::vector<DeviceRange> ranges; ///< the device ranges its last marking named
        std::uint64_t last_use{};        ///< the last packet posted that reads it
    };
    std::array<Kept, kKept> kept{};
    std::size_t count{};
    std::uint64_t marked_generation{~std::uint64_t{0}};
};


/// R, at an image registration: counts the leftover; returns true when it applies (the caller logs within a budget).
inline thread_local std::uint64_t preparing_packet{};

[[nodiscard]] inline bool ImageRegistered(std::uint64_t address, std::uint64_t size) {
    Marks* const marks = SessionLifecycle::Current().Hooks().render_pages.load(std::memory_order_acquire);
    if (marks == nullptr) {
        return false;
    }
    marks->MarkImage(address, size);
    if (playing_dispatch) {
        counters.dispatch_images.fetch_add(1, std::memory_order_relaxed);
    }
    if (playing_packet == 0 || !marks->WrittenAfter(address, size, playing_packet)) {
        return false;
    }
    counters.read_ahead.fetch_add(1, std::memory_order_relaxed);
    return true;
}

} // namespace VideoCommon::RenderPages
