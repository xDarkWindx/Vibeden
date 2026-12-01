// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

/// EDEN_LOT_CENSUS=1 (docs/critical-path-study.md 10.152 SB1, a measurement counter of AGENTS.md 4.1, removed once the
/// download-lot contract SB2 is decided). It changes no behaviour: it counts, per lot a fence commit seals, who adds to it and
/// who subtracts from it, by thread and by the state of that thread; what a commit on the render thread sees while newer
/// packets are queued; the render thread's submissions inside a packet, by site; and the callers of ClearDownload.
///
/// The lots: Download (BufferCache::uncommitted_gpu_modified_ranges, the lot the fence commit copies), InFlight (the copies
/// a commit made, until the fence delivers them: async_downloads), Early (early_pending), Texture (uncommitted_downloads, adds
/// only: nothing subtracts from it), and the query cache's: the sample packets (pending_flush), the transform feedback and
/// the primitives streamers (pending_flush_queries) and the payload streamer (pending_sync, which the commit's NotifyWFI
/// writes).
///
/// Off: one read of a static bool per site. On: the thread's classification (thread-local reads, two function pointers
/// installed once by the rasterizer before the threads that call them run) and one relaxed fetch_add per counted event. No
/// lock, no wait and no work moved to another thread. The header has no dependency on the emulator (the harnesses of
/// fence_manager.h and buffer_cache.h compile it); the log line and the report live in vk_rasterizer.cpp.
namespace VideoCommon::LotCensus {

[[nodiscard]] inline bool Enabled() {
    static const bool enabled = [] {
        const char* const value = std::getenv("EDEN_LOT_CENSUS");
        return value != nullptr && value[0] == '1' && value[1] == '\0';
    }();
    return enabled;
}

enum class Lot : std::uint8_t { Download, InFlight, Early, Texture, QuerySamples, QueryTfb, QueryPrimitives, QueryGuest, Count };
inline constexpr std::array<const char*, static_cast<std::size_t>(Lot::Count)> LOT_NAMES{
    "buffer download lot", "fence copies in flight", "early_pending", "texture download lot",
    "query samples (pending_flush)", "query tfb (pending_flush_queries)", "query primitives (pending_flush_queries)",
    "query payload (pending_sync)"};

/// The thread and its state, at the moment of the event. Back: the thread that prepares draws (BackStats::is_draw_thread):
/// preparing a draw or posted operation (RenderHalves EHalf), or not, with the render thread caught up or behind. Render: the
/// render thread, in a posted packet or in a body lent by the back. Fence: the fence thread. Core: any other thread (the
/// guest cores, the services, the front).
enum class Where : std::uint8_t { BackPreparing, BackCaughtUp, BackBehind, Core, RenderPacket, RenderLent, Fence, Count };
inline constexpr std::array<const char*, static_cast<std::size_t>(Where::Count)> WHERE_NAMES{
    "back preparing", "back caught up", "back, R behind", "other thread", "render in a packet", "render lent", "fence thread"};
inline constexpr std::array<const char*, static_cast<std::size_t>(Where::Count)> WHERE_SHORT{"bp", "bc", "bb", "co", "rp", "rl", "fe"};

/// The callers of BufferCache::ClearDownload (and the one direct subtraction that is not a caller: Kept).
enum class ClearSite : std::uint8_t {
    WriteMemory,
    CollectReadCopies,
    DMACopyDevice,
    DMAClearDevice,
    DiscardWrite,
    InlineMemory,
    DownloadBufferMemory,
    Kept,
    Count
};
inline constexpr std::array<const char*, static_cast<std::size_t>(ClearSite::Count)> CLEAR_SITE_NAMES{
    "WriteMemory", "CollectReadCopies", "DMACopyDevice", "DMAClearDevice", "ObtainCPUBuffer DiscardWrite", "InlineMemory",
    "DownloadBufferMemory", "CollectReadCopiesKept (direct, not a ClearDownload call)"};

/// What the thread was doing when it asked the scheduler to submit (SubmitScope); Untagged is any other site.
enum class SubmitSite : std::uint8_t {
    Untagged,
    FlushWork,
    FlushCommands,
    TickFrame,
    DispatchListCopies,
    FenceQueue,
    QueryCounterDrain,
    QueryPresync,
    TextureRuntimeFinish,
    BufferRuntimeFinish,
    BufferRuntimeHostRead,
    AstcTexture,
    AstcComputePass,
    Count
};
inline constexpr std::array<const char*, static_cast<std::size_t>(SubmitSite::Count)> SUBMIT_SITE_NAMES{
    "untagged", "FlushWork", "FlushCommands", "TickFrame", "DispatchCompute list copies", "InnerFence::Queue",
    "samples counter drain Finish", "samples presync Finish", "TextureCacheRuntime::Finish", "BufferCacheRuntime::Finish",
    "BufferCacheRuntime::SubmitForHostRead", "ASTC flush (texture cache)", "ASTC flush (compute pass)"};

inline constexpr std::size_t kLots = static_cast<std::size_t>(Lot::Count);
inline constexpr std::size_t kWheres = static_cast<std::size_t>(Where::Count);
inline constexpr std::size_t kClearSites = static_cast<std::size_t>(ClearSite::Count);
inline constexpr std::size_t kSubmitSites = static_cast<std::size_t>(SubmitSite::Count);

template <std::size_t Rows>
using Table = std::array<std::array<std::atomic<std::uint64_t>, kWheres>, Rows>;

struct Counters {
    Table<kLots> add{};            ///< an addition to the lot, by thread
    Table<kLots> sub{};            ///< a subtraction from the lot, by thread
    Table<kLots> sub_nonempty{};   ///< ... of those, the ones that found the lot non-empty
    Table<kLots> commit{};         ///< the fence commit that seals the lot (the early copy for Early), by thread
    Table<kLots> commit_nonempty{};
    std::array<std::atomic<std::uint64_t>, kLots> commit_newer{};          ///< on the render thread with a newer packet queued
    std::array<std::atomic<std::uint64_t>, kLots> commit_newer_nonempty{}; ///< ... and the lot non-empty: must be 0 today
    Table<kClearSites> clear{};    ///< ClearDownload by caller and thread
    std::array<std::atomic<std::uint64_t>, kWheres> fence_commit{};        ///< FenceManager::CommitAsyncFlushes, by thread
    std::atomic<std::uint64_t> fence_commit_newer{};                       ///< on the render thread with a newer packet queued
    std::array<std::atomic<std::uint64_t>, kWheres> accumulate{};          ///< AccumulateFlushes that moved a non-empty lot
    std::array<std::atomic<std::uint64_t>, kSubmitSites> submit_render{};  ///< the render thread's submissions, by site
    std::array<std::atomic<std::uint64_t>, kSubmitSites> submit_packet{};  ///< ... inside a posted packet
    std::array<std::atomic<std::uint64_t>, kSubmitSites> submit_newer{};   ///< ... with a newer packet queued
};
inline Counters counters{};

using WhereFn = Where (*)() noexcept;
using NewerFn = bool (*)() noexcept;
/// Installed once by the rasterizer (before the render thread starts), cleared when the render thread is joined. Null: every
/// thread is Other, and no commit sees a newer packet.
inline std::atomic<WhereFn> where_probe{nullptr};
inline std::atomic<NewerFn> newer_probe{nullptr};
/// Set once by the fence thread when it starts. Own to the thread.
inline thread_local bool fence_thread{false};
inline thread_local SubmitSite submit_site{SubmitSite::Untagged};

inline void SetProbes(WhereFn where, NewerFn newer) noexcept {
    where_probe.store(where, std::memory_order_release);
    newer_probe.store(newer, std::memory_order_release);
}

[[nodiscard]] inline Where Here() noexcept {
    if (fence_thread) {
        return Where::Fence;
    }
    const WhereFn probe = where_probe.load(std::memory_order_acquire);
    return probe != nullptr ? probe() : Where::Core;
}
[[nodiscard]] inline bool IsRender(Where where) noexcept {
    return where == Where::RenderPacket || where == Where::RenderLent;
}
/// On the render thread: whether a packet newer than the one it plays is already posted.
[[nodiscard]] inline bool NewerQueued() noexcept {
    const NewerFn probe = newer_probe.load(std::memory_order_acquire);
    return probe != nullptr && probe();
}

inline void Bump(std::atomic<std::uint64_t>& counter, std::uint64_t n = 1) noexcept {
    counter.fetch_add(n, std::memory_order_relaxed);
}

/// An addition to `lot` (`n` ranges).
inline void NoteAdd(Lot lot, std::uint64_t n = 1) noexcept {
    if (!Enabled()) [[likely]] {
        return;
    }
    Bump(counters.add[static_cast<std::size_t>(lot)][static_cast<std::size_t>(Here())], n);
}

/// A subtraction from `lot`; `nonempty`: the lot held something when it was asked.
inline void NoteSub(Lot lot, bool nonempty) noexcept {
    if (!Enabled()) [[likely]] {
        return;
    }
    const auto row = static_cast<std::size_t>(lot);
    const auto where = static_cast<std::size_t>(Here());
    Bump(counters.sub[row][where]);
    if (nonempty) {
        Bump(counters.sub_nonempty[row][where]);
    }
}

/// BufferCache::ClearDownload by `site`: the subtraction from the download lot (the in-flight copies are noted by the
/// caller of this one, with their own emptiness).
inline void NoteClear(ClearSite site, bool lot_nonempty) noexcept {
    if (!Enabled()) [[likely]] {
        return;
    }
    Bump(counters.clear[static_cast<std::size_t>(site)][static_cast<std::size_t>(Here())]);
    NoteSub(Lot::Download, lot_nonempty);
}

/// The commit that seals `lot` (what the fence copies; for Early, the early copy that takes the pending ranges).
inline void NoteCommit(Lot lot, bool nonempty) noexcept {
    if (!Enabled()) [[likely]] {
        return;
    }
    const auto row = static_cast<std::size_t>(lot);
    const Where where = Here();
    Bump(counters.commit[row][static_cast<std::size_t>(where)]);
    if (nonempty) {
        Bump(counters.commit_nonempty[row][static_cast<std::size_t>(where)]);
    }
    if (IsRender(where) && NewerQueued()) {
        Bump(counters.commit_newer[row]);
        if (nonempty) {
            Bump(counters.commit_newer_nonempty[row]);
        }
    }
}

/// FenceManager::CommitAsyncFlushes, once per fence, before it asks the caches.
inline void NoteFenceCommit() noexcept {
    if (!Enabled()) [[likely]] {
        return;
    }
    const Where where = Here();
    Bump(counters.fence_commit[static_cast<std::size_t>(where)]);
    if (IsRender(where) && NewerQueued()) {
        Bump(counters.fence_commit_newer);
    }
}

/// BufferCache::AccumulateFlushes that moves a non-empty download lot to the committed list.
inline void NoteAccumulate() noexcept {
    if (!Enabled()) [[likely]] {
        return;
    }
    Bump(counters.accumulate[static_cast<std::size_t>(Here())]);
}

/// Names the site of the submissions made while it lives (nested scopes restore the outer one).
class SubmitScope {
public:
    explicit SubmitScope(SubmitSite site) noexcept {
        if (Enabled()) [[unlikely]] {
            previous = submit_site;
            submit_site = site;
            active = true;
        }
    }
    ~SubmitScope() {
        if (active) [[unlikely]] {
            submit_site = previous;
        }
    }
    SubmitScope(const SubmitScope&) = delete;
    SubmitScope& operator=(const SubmitScope&) = delete;

private:
    SubmitSite previous{SubmitSite::Untagged};
    bool active{};
};

/// Scheduler::SubmitExecution, before it submits: counts only the render thread's.
inline void NoteSubmission() noexcept {
    if (!Enabled()) [[likely]] {
        return;
    }
    const Where where = Here();
    if (!IsRender(where)) {
        return;
    }
    const auto site = static_cast<std::size_t>(submit_site);
    Bump(counters.submit_render[site]);
    if (where == Where::RenderPacket) {
        Bump(counters.submit_packet[site]);
        if (NewerQueued()) {
            Bump(counters.submit_newer[site]);
        }
    }
}

} // namespace VideoCommon::LotCensus
